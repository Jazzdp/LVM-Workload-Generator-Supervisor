#!/bin/bash

# Define variables
DISK_FILE="/tmp/virtual_disk.img"
LOOP_DEV=""
VG_NAME="vg_proj"

echo "--------------------------------------------------"
echo "Creating Virtual Disk (10GB) for LVM Testing"
echo "--------------------------------------------------"

# 1. Create a 10GB file if it doesn't exist
if [ ! -f "$DISK_FILE" ]; then
    echo "[1/7] Creating 10GB file..."
    dd if=/dev/zero of="$DISK_FILE" bs=1M count=10240 status=progress
else
    echo "[1/7] Disk file already exists."
fi

# 2. Find the next available loop device (e.g., /dev/loop0, /dev/loop1)
echo "[2/7] Attaching loop device..."
LOOP_DEV=$(losetup -f)
losetup "$LOOP_DEV" "$DISK_FILE"
echo "Mounted virtual disk as $LOOP_DEV"

# 3. Create Physical Volume (PV)
echo "[3/7] Creating PV..."
pvcreate -y "$LOOP_DEV"

# 4. Create Volume Group (VG)
echo "[4/7] Creating VG..."
vgcreate "$VG_NAME" "$LOOP_DEV"

# 5. Create Logical Volumes (LVs)
echo "[5/7] Creating LVs (2GB each)..."
lvcreate -y -L 2G -n lv1 "$VG_NAME"
lvcreate -y -L 2G -n lv2 "$VG_NAME"

# 6. Format as ext4
echo "[6/7] Formatting as ext4..."
mkfs.ext4 -F /dev/$VG_NAME/lv1
mkfs.ext4 -F /dev/$VG_NAME/lv2

# 7. Mount them
echo "[7/7] Mounting..."
mkdir -p /mnt/lv1 /mnt/lv2
mount /dev/$VG_NAME/lv1 /mnt/lv1
mount /dev/$VG_NAME/lv2 /mnt/lv2

echo "--------------------------------------------------"
echo "Setup Complete!"
echo "--------------------------------------------------"
df -h /mnt/lv1 /mnt/lv2
echo "--------------------------------------------------"
vgs "$VG_NAME"
echo "--------------------------------------------------"
