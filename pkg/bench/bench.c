/*
 * CalcIDE system performance benchmark
 * Prints raw numbers for VM speed, malloc, integer/float loops, etc.
 * Compile and run with: cc bench.c && run
 * Or install as package and type: bench
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#define ITER_SMALL   100000
#define ITER_MED     1000000
#define ITER_LARGE   5000000

static double now_ms(void) {
    /* Approximate timing using clock() if available, else simple counter */
    return (double)clock() / (CLOCKS_PER_SEC / 1000.0);
}

static void bench_integer(void) {
    long long i, sum = 0;
    double t0, t1;

    printf("Integer loop (%d iterations)...\n", ITER_LARGE);
    t0 = now_ms();
    for (i = 0; i < ITER_LARGE; i++) {
        sum += i * 3 + 7;
        sum ^= (i << 1);
    }
    t1 = now_ms();
    printf("  result=%lld  time=%.1f ms  (%.0f ops/ms)\n",
           sum, t1 - t0, ITER_LARGE / (t1 - t0 + 0.001));
}

static void bench_float(void) {
    double x = 1.0001, sum = 0.0;
    long i;
    double t0, t1;

    printf("Float loop (%d iterations)...\n", ITER_MED);
    t0 = now_ms();
    for (i = 0; i < ITER_MED; i++) {
        x = x * 1.0000001 + 0.0000001;
        sum += x;
    }
    t1 = now_ms();
    printf("  result=%.6f  time=%.1f ms\n", sum, t1 - t0);
}

static void bench_malloc(void) {
    void *ptrs[1000];
    int i, n = 800;
    double t0, t1;

    printf("Malloc/free (%d x 64-4096 byte blocks)...\n", n);
    t0 = now_ms();
    for (i = 0; i < n; i++) {
        size_t sz = 64 + (i % 64) * 64;
        ptrs[i] = malloc(sz);
        if (ptrs[i]) memset(ptrs[i], i & 0xff, sz > 16 ? 16 : sz);
    }
    for (i = 0; i < n; i++) free(ptrs[i]);
    t1 = now_ms();
    printf("  time=%.1f ms\n", t1 - t0);
}

static void bench_string(void) {
    char buf[256];
    int i;
    double t0, t1;

    printf("String operations (%d iterations)...\n", ITER_MED);
    t0 = now_ms();
    for (i = 0; i < ITER_MED; i++) {
        sprintf(buf, "test-%d-%d", i, i * 2);
        if (strlen(buf) < 5) break;
    }
    t1 = now_ms();
    printf("  time=%.1f ms\n", t1 - t0);
}

static void bench_recursion(int n) {
    if (n <= 0) return;
    bench_recursion(n - 1);
}

static void bench_call(void) {
    double t0, t1;
    int i;

    printf("Function call overhead (recursive depth 20, %d times)...\n", ITER_SMALL);
    t0 = now_ms();
    for (i = 0; i < ITER_SMALL; i++)
        bench_recursion(20);
    t1 = now_ms();
    printf("  time=%.1f ms\n", t1 - t0);
}

int main(void) {
    double start = now_ms();

    printf("=== CalcIDE Performance Benchmark ===\n");
    printf("Raw numbers for current system\n\n");

    bench_integer();
    bench_float();
    bench_malloc();
    bench_string();
    bench_call();

    printf("\nTotal benchmark time: %.1f ms\n", now_ms() - start);
    printf("Done.\n");

    /* Optional: write results to the package data file */
    FILE *f = fopen("/pkg/benchpkg/bench_results.txt", "w");
    if (!f) f = fopen("bench_results.txt", "w");
    if (f) {
        fprintf(f, "Benchmark completed at clock=%.0f\n", now_ms());
        fclose(f);
        printf("(results also written to bench_results.txt)\n");
    }

    return 0;
}
