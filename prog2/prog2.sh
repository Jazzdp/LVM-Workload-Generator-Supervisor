#!/bin/bash

VG_NAME="$1"
THRESHOLD_PCT="${2:-90}"
TARGET_PCT="${3:-70}"
INTERVAL="${4:-5}"
DRY_RUN=0

OPS=0
E_CHECK=1
E_EXT=50
E_PROG2=0

LOG_DIR="$(dirname "$0")/../logs"
mkdir -p "$LOG_DIR"
LOG_FILE="$LOG_DIR/supervisor.csv"

if [ -z "$VG_NAME" ]; then
    echo "Usage: sudo ./prog2.sh <vg_name> [threshold_pct] [target_pct] [interval_s]"
    exit 1
fi

echo "--------------------------------------------------"
echo "Starting LVM Supervisor"
echo "VG: $VG_NAME | Threshold: ${THRESHOLD_PCT}% | Target: ${TARGET_PCT}%"
echo "Interval: ${INTERVAL}s | DRY RUN: $DRY_RUN"
echo "--------------------------------------------------"

[ ! -f "$LOG_FILE" ] && echo "timestamp,cycle,lv,usage_pct,action,needed_mb,free_mb,e_j,ops_cumul" > "$LOG_FILE"

CYCLE=0
NOTIFIED_70=0

while true; do
    CYCLE=$((CYCLE + 1))
    TIMESTAMP=$(date +"%Y-%m-%dT%H:%M:%S")

    FREE_MB=$(vgs --noheadings --units m --nosuffix -o vg_free "$VG_NAME" 2>/dev/null | cut -d. -f1 | tr -d ' ')
    OPS=$((OPS + 1))
    E_PROG2=$((E_PROG2 + E_CHECK))

    if [ -z "$FREE_MB" ]; then
        echo "[$TIMESTAMP] Error: Cannot read VG '$VG_NAME'"
        sleep "$INTERVAL"; continue
    fi

    # For each LV, find its mount point via /etc/mtab or /proc/mounts
    for LV_NAME in $(lvs --noheadings -o lv_name "$VG_NAME" 2>/dev/null); do
        OPS=$((OPS + 1))

        # Find the mount point for this LV
        MOUNT_PT=$(findmnt -n -o TARGET "/dev/$VG_NAME/$LV_NAME" 2>/dev/null)
        if [ -z "$MOUNT_PT" ]; then
            MOUNT_PT=$(findmnt -n -o TARGET "/dev/mapper/${VG_NAME}-${LV_NAME//-/--}" 2>/dev/null)
        fi
        if [ -z "$MOUNT_PT" ]; then
            # Not mounted: skip
            continue
        fi

        # Read usage from the MOUNT POINT (reliable, real-time)
        DF_LINE=$(df -P -m "$MOUNT_PT" 2>/dev/null | tail -1)
        LV_MB=$(echo "$DF_LINE" | awk '{print $2}')
        USED_MB=$(echo "$DF_LINE" | awk '{print $3}')
        USAGE_PCT=$(echo "$DF_LINE" | awk '{print $5}' | tr -d '%')

        [ -z "$USAGE_PCT" ] && USAGE_PCT=0

        ACTION="NONE"
        NEEDED_MB=0

        #  70% warning (once per cycle)
        if [ "$USAGE_PCT" -ge "$TARGET_PCT" ] && [ "$USAGE_PCT" -lt "$THRESHOLD_PCT" ]; then
            if [ "$NOTIFIED_70" -eq 0 ]; then
                echo "[$TIMESTAMP] ⚠️  WARNING: $LV_NAME at ${USAGE_PCT}% (target ${TARGET_PCT}% reached)"
                NOTIFIED_70=1
            fi
        fi

        if [ "$USAGE_PCT" -ge "$THRESHOLD_PCT" ]; then
            NEEDED_MB=$(( (USED_MB * 100 / TARGET_PCT) - LV_MB ))
            OPS=$((OPS + 1))

            if [ "$NEEDED_MB" -le 0 ]; then
                ACTION="SKIP_ZERO"
            elif [ "$FREE_MB" -ge "$NEEDED_MB" ]; then
                ACTION="LVEXTEND"
                E_PROG2=$((E_PROG2 + E_EXT))
                if [ "$DRY_RUN" -eq 1 ]; then
                    echo "[$TIMESTAMP] [DRY RUN] lvextend -r -L +${NEEDED_MB}M /dev/$VG_NAME/$LV_NAME"
                else
                    echo "[$TIMESTAMP] !! EXECUTING !!: lvextend -r -L +${NEEDED_MB}M /dev/$VG_NAME/$LV_NAME"
                    lvextend -r -L +${NEEDED_MB}M "/dev/$VG_NAME/$LV_NAME"
                    NOTIFIED_70=0  # reset the 70% warning after extension
                fi
                FREE_MB=$((FREE_MB - NEEDED_MB))
            else
                ACTION="VG_FULL"
                echo "[$TIMESTAMP] !!!!! ALERT !!!!!: VG full. Need ${NEEDED_MB}M, only ${FREE_MB}M free."
            fi
        fi

        echo "$TIMESTAMP,$CYCLE,$LV_NAME,$USAGE_PCT,$ACTION,$NEEDED_MB,$FREE_MB,$E_PROG2,$OPS" >> "$LOG_FILE"
    done

    echo "[$TIMESTAMP] Cycle $CYCLE | Free VG: ${FREE_MB}M | OPS: $OPS | Energy: $E_PROG2"
    sleep "$INTERVAL"
done
