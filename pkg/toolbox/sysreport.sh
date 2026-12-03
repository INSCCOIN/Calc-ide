# sysreport.sh: version, memory, disk and battery in one file
out=$(setting toolbox report)
version > $out
mem >> $out
df >> $out
battery >> $out
echo report saved in $out
