#!/bin/bash
# plot.sh — generate PNG from supervisor.csv
set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
LOG_DIR="$SCRIPT_DIR/../logs"
CSV="${1:-$LOG_DIR/supervisor.csv}"
OUT="${2:-$LOG_DIR/supervisor.png}"
GNUPLOT="${3:-$LOG_DIR/supervisor.gnuplot}"

[ ! -s "$CSV" ] && { echo "No CSV at $CSV" >&2; exit 1; }

# Filter to lv1 only, keep numeric columns; X = cycle (col 2)
# cols kept: 2=cycle, 4=usage_before, 5=usage_after
WORK=$(mktemp)
awk -F, 'NR>1 && $3=="lv1" { print $2, $4, $5 }' "$CSV" > "$WORK"
if [ ! -s "$WORK" ]; then
    echo "Error: no lv1 rows in $CSV" >&2
    rm -f "$WORK"; exit 1
fi

MAXCYCLE=$(awk 'BEGIN{m=0} {if($1>m)m=$1} END{print m}' "$WORK")

cat > "$GNUPLOT" <<EOF
set terminal pngcairo size 1200,700 enhanced font "sans,11"
set output "$OUT"
set title "LVM Volume Usage Over Time — Automatic Extension"
set xlabel "Cycle (5 s intervals)"
set ylabel "Usage (%)"
set yrange [0:110]
set xrange [0:$((MAXCYCLE + 1))]
set grid xtics ytics
set key top right
set datafile separator whitespace

set arrow 1 from graph 0, first 90 to graph 1, first 90 nohead dt 2 lc rgb "red" lw 2
set arrow 2 from graph 0, first 70 to graph 1, first 70 nohead dt 3 lc rgb "blue" lw 2
set label 1 "90% threshold" at graph 0.02, first 92 tc rgb "red"
set label 2 "70% target"    at graph 0.02, first 72 tc rgb "blue"

plot "$WORK" using 1:2 with linespoints lw 2 lc rgb "dark-green" title "usage before action", \\
     ""      using 1:3 with points pt 7 ps 1.2 lc rgb "orange" title "usage after action"
EOF

gnuplot "$GNUPLOT"
rm -f "$WORK"
echo "Wrote $OUT ($(stat -c%s "$OUT" 2>/dev/null || echo 0) bytes)"
