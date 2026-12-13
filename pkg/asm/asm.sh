# asm.sh: asm FILE.c [-p] - compile FILE.c, then show its bytecode
# (the viewer, asmview.c, is compiled the first time)
if $# < 1
  echo usage: asm FILE.c [-p]
  exit 1
end
if not exists /bin/pkg/asm/asmview.cbc
  cc /bin/pkg/asm/asmview.c -q
end
cc $1 -o /bin/pkg/asm/last.cbc -q
if failed
  echo asm: $1 does not compile
  exit 1
end
run /bin/pkg/asm/asmview.cbc /bin/pkg/asm/last.cbc $1 $2
