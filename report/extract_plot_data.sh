#!/bin/bash
CSV="$HOME/LVM-Workload-Generator-Supervisor/logs/supervisor.csv"
OUT="$HOME/LVM-Workload-Generator-Supervisor/report/plot_data.dat"

echo "# cycle usage_pct action" > "$OUT"

prev_usage=""
awk -F, 'NR>1 && $3=="lv1" { 
    usage = $4
    action = $5
    cycle = $2
    # Print if: action is not NONE, OR usage changed by >1% from last print
    if (action != "NONE" || usage != prev_usage) {
        print cycle, usage, action
        prev_usage = usage
    }
}' "$CSV" >> "$OUT"

echo "Generated $OUT with $(wc -l < "$OUT") lines"
cat "$OUT"
