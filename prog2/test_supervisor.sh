#!/bin/bash
# test_supervisor.sh

set -e

REPO="$HOME/LVM-Workload-Generator-Supervisor"
VG="vg_proj"
LV="lv1"
MOUNT="/mnt/lv1"
RUN_TS=$(date +%Y%m%d_%H%M%S)
SUP_LOG="$REPO/logs/supervisor_${RUN_TS}.log"
PROG1_LOG="$REPO/logs/prog1_${RUN_TS}.log"

mkdir -p "$REPO/logs"
mkdir -p "$MOUNT"

echo "--------------------------------------------------"
echo " STEP 1: Resetting disk to 2G for clean test"
echo "--------------------------------------------------"

# 1. Mount if not mounted
if ! mountpoint -q "$MOUNT"; then
    sudo mount "/dev/$VG/$LV" "$MOUNT"
fi

# 2. DELETE EVERYTHING inside (this is what was missing!)
echo "Deleting old files..."
sudo rm -rf "$MOUNT"/*

# 3. Unmount to shrink safely
sudo umount "$MOUNT"

# 4. Shrink the filesystem and LV
sudo e2fsck -f -y "/dev/$VG/$LV" || true
sudo lvreduce -r -f -L 2G "/dev/$VG/$LV"

# 5. Remount
sudo mount "/dev/$VG/$LV" "$MOUNT"
df -h "$MOUNT"

echo ""
echo "--------------------------------------------------"
echo " STEP 2: Starting supervisor (background, streamed)"
echo "--------------------------------------------------"
cd "$REPO/prog2"
sudo ./prog2.sh "$VG" 90 70 5 > >(tee "$SUP_LOG") 2>&1 &
SUP_PID=$!
echo "Supervisor PID: $SUP_PID -> log: $SUP_LOG"
sleep 3

echo ""
echo "--------------------------------------------------"
echo " STEP 3: Starting C simulator (bigger files for faster fill)"
echo "--------------------------------------------------"
echo "Simulator log: $PROG1_LOG"
echo "(create/delete events are written to this file, not shown)"
echo ""
cd "$REPO/prog1"
./simulator \
    --dir "$MOUNT/simulation_data" \
    --lambda-create 3 --lambda-delete 1 \
    --min-size 1000000 --max-size 3000000 \
    --duration 300 > "$PROG1_LOG" 2>&1
SIM_RC=$?

echo ""
echo "--------------------------------------------------"
echo " STEP 4: Stopping supervisor"
echo "--------------------------------------------------"
sudo pkill -9 -f "prog2.sh $VG
kill -INT $SUP_PID 2>/dev/null || true
sleep 1

echo ""
echo "--------------------------------------------------"
echo " FINAL STATE"
echo "--------------------------------------------------"
df -h "$MOUNT"
echo ""
echo "--- C program summary (last 15 lines) ---"
tail -15 "$PROG1_LOG"
echo ""
echo "--------------------------------------------------"
echo " LOGS SAVED"
echo "--------------------------------------------------"
echo "Supervisor : $SUP_LOG"
echo "Simulator  : $PROG1_LOG"
echo "CSV        : $REPO/logs/supervisor.csv"

exit $SIM_RC
