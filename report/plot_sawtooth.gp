set terminal pngcairo size 1200,700 font "Arial,11"
set output "report/sawtooth.png"
set title "LVM Volume Usage Over Time - Automatic Extension" font "Arial,13"
set xlabel "Cycle (T)"
set ylabel "Usage (%)"
set yrange [0:110]
set grid
set key top right
set arrow 1 from graph 0, first 90 to graph 1, first 90 nohead lc rgb "red" lw 2 dt 2
set label 1 "90% threshold" at graph 0.02, first 92 tc rgb "red"
set arrow 2 from graph 0, first 70 to graph 1, first 70 nohead lc rgb "blue" lw 2 dt 3
set label 2 "70% target" at graph 0.02, first 72 tc rgb "blue"
set datafile separator comma
plot "logs/supervisor.csv" every ::1 using 2:4 with lines lc rgb "dark-green" lw 2 title "lv1 usage"
