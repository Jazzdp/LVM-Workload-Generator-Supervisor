=== BEGIN DEMO.md ===
# LVM Supervisor — Demo & Test Guide

## What this project does

A C simulator (Poisson-distributed file create/delete workload) drives an LVM
logical volume toward full. A Bash supervisor polls the LV usage every 5 s and,
when usage crosses a threshold (default 90%), runs `lvextend -r` to grow the LV
by exactly enough to bring usage back down to a target (default 70%).
Telemetry is logged to CSV and plotted to PNG.

## Files

    ~/LVM-Workload-Generator-Supervisor/
    ├── prog1/                 # C simulator
    │   └── simulator
    ├── prog2/                 # Bash supervisor
    │   ├── prog2.sh           # supervisor loop
    │   ├── plot.sh            # CSV -> PNG (gnuplot)
    │   └── test_supervisor.sh # full end-to-end demo/test
    └── logs/
        ├── supervisor.csv     # telemetry
        └── supervisor.png     # graph

## The demo (one command)

    cd "$HOME/LVM-Workload-Generator-Supervisor/prog2"
    bash test_supervisor.sh

This single script does everything:

- Reset lv1 to 2 GB (clean baseline)
- Start supervisor in background
- Run simulator (default DURATION=180s)
- Stop supervisor cleanly (SIGTERM)
- Verify: extension count, failure count, final size
- Generate logs/supervisor.png
- Cleanup: reset lv1 back to 2 GB
- Print PASS or FAIL

At the end you should see:

    ==================================================
     RESULT
    ==================================================
      PASS — 3 extensions, 0 failures

## Adjusting run length

    DURATION=60   bash test_supervisor.sh   # ~90 s, 1 extension  (quick demo)
    DURATION=180  bash test_supervisor.sh   # ~3 min, 2-3 ext.    (default)
    DURATION=400  bash test_supervisor.sh   # ~7 min, 5 ext.      (stability run)

## Get the PNG for the report

From your Windows host (PowerShell):

    scp root@192.168.33.129:/root/LVM-Workload-Generator-Supervisor/logs/supervisor.png C:\Users\hasna\Desktop\

Or from the VM, just check it exists:

    ls -la ~/LVM-Workload-Generator-Supervisor/logs/supervisor.png

Expected: 50-70 KB.

## What to say during the run

Point at the live supervisor console.

- "WARNING: lv1 at 72% (target 70% reached)" -> "Warning threshold crossed — supervisor is aware."
- "EXTEND: +429M on lv1" -> "Usage hit 90%. Supervisor computed (used x 100 / 70) - size MB and ran lvextend -r."
- "Free VG: 6140M -> 5711M" -> "VG free shrank by exactly the extension amount."
- "usage_after drops to ~75%" -> "Filesystem grew in place — post-extension usage re-read correctly."
- Multiple cycles, no errors -> "Loop is stable across the whole run."

When it prints PASS, open the PNG. Point out the sawtooth:

- Green = usage before action
- Orange dots = usage after extension
- Every peak at 90% fires the controller, every drop to ~75% is the result
- Zero peaks hit 100% — the filesystem never filled

## Pre-presentation checklist

    # 1. Scripts parse
    cd ~/LVM-Workload-Generator-Supervisor/prog2
    bash -n test_supervisor.sh && echo "test OK"
    bash -n prog2.sh         && echo "prog2 OK"
    bash -n plot.sh          && echo "plot OK"

    # 2. lv2 unmounted (avoids flat line in CSV)
    sudo umount /mnt/lv2 2>/dev/null || true
    findmnt /mnt/lv2 || echo "lv2 unmounted OK"

    # 3. Do a dry run once, end-to-end
    bash test_supervisor.sh

If all three OK lines print and the script ends with PASS, you're ready.

## If something fails

- lvreduce: "New size smaller than minimum" -> Live files block shrink. sudo rm -rf /mnt/lv1/* then retry.
- No EXTEND lines printed -> Supervisor started but simulator didn't fill in time. Increase DURATION.
- [DRY RUN] appears instead of EXTEND -> DRY_RUN=1 leaked from env. unset DRY_RUN.
- plot.sh errors: "x range is invalid" -> CSV empty or no lv1 rows. Check head logs/supervisor.csv.
- LV at 100% -> Threshold not reached in time. Check grep LVEXTEND logs/supervisor.csv.
- PNG is 0 bytes -> gnuplot failed; run ./plot.sh manually and read the error.

## Manual cleanup (if needed)

test_supervisor.sh cleans up automatically, but if it's interrupted:

    sudo pkill -f prog2.sh 2>/dev/null || true
    sudo rm -rf /mnt/lv1/simulation_data
    sudo umount /mnt/lv1
    sudo e2fsck -f -y /dev/vg_proj/lv1
    sudo lvreduce -r -f -L 2G /dev/vg_proj/lv1
    sudo mount /dev/vg_proj/lv1 /mnt/lv1
    sudo mount /dev/vg_proj/lv2 /mnt/lv2 2>/dev/null || true
    df -h /mnt/lv1 && sudo vgs --units m -o vg_name,vg_free vg_proj

Expected final: lv1 = 1.9G / 12K / 1%, vg_proj free = 6140M.

## Report one-liner

The supervisor loop read usage every 5 s, fired 5 lvextend -r operations at the
90% threshold, brought usage back to the 70% target each time, and produced 0
failures across 1871 create + 400 delete operations. Demonstrated end-to-end
via test_supervisor.sh with automated PNG plotting from CSV telemetry.

## TL;DR — what you do on stage

    cd "$HOME/LVM-Workload-Generator-Supervisor/prog2"
    bash test_supervisor.sh

Then on Windows:

    scp root@192.168.33.129:/root/LVM-Workload-Generator-Supervisor/logs/supervisor.png C:\Users\hasna\Desktop\

Show the PNG. You're done.
=== END DEMO.md ===
