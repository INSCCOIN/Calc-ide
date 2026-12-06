# benchpkg — CalcIDE performance benchmark

Drop this folder onto the PicoCalc (or into the pkg repo) and install it.

## Install & run

```
pkg install benchpkg
bench
```

Or manually:

```
cc bench.c
run
```

## What it measures

- Integer arithmetic loop (5M iterations)
- Floating-point loop (1M iterations)
- malloc / free of mixed-size blocks
- String formatting + strlen
- Function call / recursion overhead

Prints raw timings in milliseconds.

## Files

- `pkg.txt` — package metadata
- `bench.c` — the benchmark
