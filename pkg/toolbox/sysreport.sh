# sysreport.sh: version and memory in one file (live view: pkg install top)
out=$(setting toolbox report)
version > $out
mem >> $out
echo report saved in $out
