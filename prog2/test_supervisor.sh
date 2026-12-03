#!/bin/bash
# test_supervisor.sh — full end-to-end demo: reset → run → verify → cleanup
set -euo pipefail

REPO="$HOME/LVM-Workload-Generator-Supervisor"
VG="vg_proj"
LV="lv1"
MOUNT="/mnt/lv1"
DURATION="${DURATION:-180}"           # override: DURATION=60 bash test_supervisor.sh
RUN_TS=$(date +%Y%m%d_%H%M%S)
SUP_LOG="$REPO/logs/supervisor_${RUN_TS}.log"
PROG1_LOG="$REPO/logs/prog1_${RUN_TS}.log"
SUP_PIDFILE="$REPO/logs/supervisor.pid"

mkdir -p "$REPO/logs" "$MOUNT"

cleanup_files() {
    sudo rm -rf "$MOUNT"/simulation_data "$MOUNT"/filler* 2>/dev/null || true
}

reset_lv() {
    if mountpoint -q "$MOUNT"; then
        cleanup_files
        sudo umount "$MOUNT"
    fi
    sudo e2fsck -f -y "/dev/$VG/$LV"
    sudo lvreduce -r -f -L 2G "/dev/$VG/$LV"
    sudo mount "/dev/$VG/$LV" "$MOUNT"
}

echo "=================================================="
echo " STEP 1: Reset $LV to 2 GB (clean baseline)"
echo "=================================================="
reset_lv
df -h "$MOUNT"
sudo vgs --units m -o vg_name,vg_free "$VG"

echo ""
echo "=================================================="
echo " STEP 2: Start supervisor (background)"
echo "=================================================="
cd "$REPO/prog2"
rm -f "$REPO/logs/supervisor.csv"
sudo bash -c "echo \$\$ > '$SUP_PIDFILE'; exec ./prog2.sh '$VG' 90 70 5" \
    > >(tee "$SUP_LOG") 2>&1 &
sleep 3
SUP_PID=$(cat "$SUP_PIDFILE" 2>/dev/null || echo "?")
echo "Supervisor PID: $SUP_PID -> $SUP_LOG"

echo ""
echo "=================================================="
echo " STEP 3: Run simulator (${DURATION}s)"
echo "=================================================="
cd "$REPO/prog1"
./simulator \
    --dir "$MOUNT/simulation_data" \
    --lambda-create 5 --lambda-delete 1 \
    --min-size 2000000 --max-size 4000000 \
    --duration "$DURATION" > "$PROG1_LOG" 2>&1
SIM_RC=$?

echo ""
echo "=================================================="
echo " STEP 4: Stop supervisor gracefully"
echo "=================================================="
if [ "$SUP_PID" != "?" ]; then
    sudo kill -TERM "$SUP_PID" 2>/dev/null || true
    for _ in $(seq 1 20); do
        sudo kill -0 "$SUP_PID" 2>/dev/null || break
        sleep 0.5
    done
    sudo kill -KILL "$SUP_PID" 2>/dev/null || true
fi

echo ""
echo "=================================================="
echo " STEP 5: Verify results"
echo "=================================================="
EXT_OK=$(grep -c ",LVEXTEND," "$REPO/logs/supervisor.csv" || true)
EXT_FAIL=$(grep -cE "LVEXTEND_FAIL|VG_FULL" "$REPO/logs/supervisor.csv" || true)

echo "  Extensions fired:      $EXT_OK"
echo "  Extension failures:    $EXT_FAIL"
echo "  Simulator exit code:   $SIM_RC"
echo "  Final LV size:         $(sudo lvs --noheadings -o lv_size "$VG/$LV" | tr -d ' ')"
echo "  Final FS usage:        $(df -h "$MOUNT" | tail -1 | awk '{print $5}')"

echo ""
echo "=================================================="
echo " STEP 6: Generate plot"
echo "=================================================="
"$REPO/prog2/plot.sh"
ls -la "$REPO/logs/supervisor.png"

echo ""
echo "=================================================="
echo " STEP 7: Cleanup (reset $LV to 2 GB, restore $MOUNT)"
echo "=================================================="
reset_lv
df -h "$MOUNT"
sudo vgs --units m -o vg_name,vg_free "$VG"
echo "Cleanup done. Ready for another run."

echo ""
echo "=================================================="
echo " RESULT"
echo "=================================================="
if [ "$EXT_OK" -ge 1 ] && [ "$EXT_FAIL" -eq 0 ] && [ "$SIM_RC" -eq 0 ]; then
    echo "  PASS — $EXT_OK extensions, 0 failures"
    exit 0
else
    echo "  FAIL — extensions=$EXT_OK failures=$EXT_FAIL sim_rc=$SIM_RC"
    exit 1
fi
