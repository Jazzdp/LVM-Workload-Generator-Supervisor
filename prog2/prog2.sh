#!/bin/bash
# prog2.sh — LVM supervisor with robust logging and Gnuplot generation
# Usage: sudo ./prog2.sh <vg_name> [threshold_pct] [target_pct] [interval_s]

set -u

VG_NAME="${1:-}"
THRESHOLD_PCT="${2:-90}"
TARGET_PCT="${3:-70}"
INTERVAL="${4:-5}"
DRY_RUN="${DRY_RUN:-0}"

if [ -z "$VG_NAME" ]; then
    echo "Usage: sudo $0 <vg_name> [threshold_pct] [target_pct] [interval_s]" >&2
    exit 1
fi
if [ "$TARGET_PCT" -ge "$THRESHOLD_PCT" ]; then
    echo "Error: target_pct ($TARGET_PCT) must be < threshold_pct ($THRESHOLD_PCT)" >&2
    exit 1
fi

SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
LOG_DIR="$SCRIPT_DIR/../logs"
mkdir -p "$LOG_DIR"
LOG_FILE="$LOG_DIR/supervisor.csv"
PLOT_FILE="$LOG_DIR/supervisor.gnuplot"
PNG_FILE="$LOG_DIR/supervisor.png"

# CSV header — include post-extension usage for correct plotting
if [ ! -f "$LOG_FILE" ]; then
    echo "timestamp,cycle,lv,usage_before_pct,usage_after_pct,action,needed_mb,free_mb_before,free_mb_after,lv_size_mb,used_mb" > "$LOG_FILE"
fi

# Clean shutdown
STOP=0
trap 'STOP=1; echo "[$(date +%H:%M:%S)] SIGTERM/SIGINT received, exiting after current cycle"' SIGINT SIGTERM

echo "--------------------------------------------------"
echo "Starting LVM Supervisor (PID $$)"
echo "VG: $VG_NAME | Threshold: ${THRESHOLD_PCT}% | Target: ${TARGET_PCT}%"
echo "Interval: ${INTERVAL}s | DRY RUN: $DRY_RUN"
echo "Log: $LOG_FILE"
echo "--------------------------------------------------"

CYCLE=0
declare -A NOTIFIED_70

get_free_mb() {
    vgs --noheadings --units m --nosuffix -o vg_free "$VG_NAME" 2>/dev/null \
        | awk '{printf "%d", $1}'
}

while [ "$STOP" -eq 0 ]; do
    CYCLE=$((CYCLE + 1))
    TIMESTAMP=$(date +"%Y-%m-%dT%H:%M:%S")

    FREE_MB=$(get_free_mb)
    if [ -z "$FREE_MB" ]; then
        echo "[$TIMESTAMP] Error: cannot read VG '$VG_NAME'" >&2
        sleep "$INTERVAL"; continue
    fi

    for LV_NAME in $(lvs --noheadings -o lv_name "$VG_NAME" 2>/dev/null); do
        MOUNT_PT=$(findmnt -n -o TARGET "/dev/$VG_NAME/$LV_NAME" 2>/dev/null)
        [ -z "$MOUNT_PT" ] && MOUNT_PT=$(findmnt -n -o TARGET "/dev/mapper/${VG_NAME}-${LV_NAME//-/--}" 2>/dev/null)
        [ -z "$MOUNT_PT" ] && continue

        read -r LV_MB USED_MB USAGE_PCT < <(
            df -P -m "$MOUNT_PT" 2>/dev/null | awk 'NR==2 {gsub("%","",$5); print $2, $3, $5}'
        )
        [ -z "$USAGE_PCT" ] && USAGE_PCT=0

        USAGE_BEFORE=$USAGE_PCT
        USAGE_AFTER=$USAGE_PCT
        FREE_BEFORE=$FREE_MB
        ACTION="NONE"
        NEEDED_MB=0

        if [ "$USAGE_PCT" -ge "$TARGET_PCT" ] && [ "$USAGE_PCT" -lt "$THRESHOLD_PCT" ]; then
            if [ "${NOTIFIED_70[$LV_NAME]:-0}" -eq 0 ]; then
                echo "[$TIMESTAMP] WARNING: $LV_NAME at ${USAGE_PCT}% (target ${TARGET_PCT}% reached)"
                NOTIFIED_70[$LV_NAME]=1
            fi
        fi

        if [ "$USAGE_PCT" -ge "$THRESHOLD_PCT" ]; then
            # needed to bring usage down to TARGET_PCT
            NEEDED_MB=$(( (USED_MB * 100 + TARGET_PCT - 1) / TARGET_PCT - LV_MB ))
            [ "$NEEDED_MB" -lt 1 ] && NEEDED_MB=1

            if [ "$FREE_MB" -lt "$NEEDED_MB" ]; then
                ACTION="VG_FULL"
                echo "[$TIMESTAMP] ALERT: VG full. Need ${NEEDED_MB}M, only ${FREE_MB}M free." >&2
            elif [ "$DRY_RUN" -eq 1 ]; then
                ACTION="LVEXTEND_DRY"
                echo "[$TIMESTAMP] [DRY RUN] lvextend -r -L +${NEEDED_MB}M /dev/$VG_NAME/$LV_NAME"
            else
                ACTION="LVEXTEND"
                echo "[$TIMESTAMP] EXTEND: +${NEEDED_MB}M on $LV_NAME"
                if lvextend -r -L +${NEEDED_MB}M "/dev/$VG_NAME/$LV_NAME" >/dev/null 2>&1; then
                    FREE_MB=$((FREE_MB - NEEDED_MB))
                    # re-read usage after extension
                    read -r LV_MB USED_MB USAGE_AFTER < <(
                        df -P -m "$MOUNT_PT" 2>/dev/null | awk 'NR==2 {gsub("%","",$5); print $2, $3, $5}'
                    )
                    NOTIFIED_70[$LV_NAME]=0
                else
                    ACTION="LVEXTEND_FAIL"
                    echo "[$TIMESTAMP] ERROR: lvextend failed on $LV_NAME" >&2
                fi
            fi
        fi

        echo "$TIMESTAMP,$CYCLE,$LV_NAME,$USAGE_BEFORE,$USAGE_AFTER,$ACTION,$NEEDED_MB,$FREE_BEFORE,$FREE_MB,$LV_MB,$USED_MB" >> "$LOG_FILE"
    done

    echo "[$TIMESTAMP] Cycle $CYCLE | Free VG: ${FREE_MB}M"
    sleep "$INTERVAL"
done

echo "[$(date +%H:%M:%S)] Supervisor exiting cleanly after $CYCLE cycles."
