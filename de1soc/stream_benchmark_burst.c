#define _POSIX_C_SOURCE 200809L
#include <errno.h>
#include <fcntl.h>
#include <inttypes.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <time.h>
#include <unistd.h>

/* Cyclone V HPS lightweight HPS-to-FPGA bridge */
#define FPGA_LW_BASE 0xFF200000UL
#define MAP_SIZE     4096UL
#define STREAM_BASE  0x100U
#define INPUT_DATA   (STREAM_BASE + 0x00U)
#define OUTPUT_DATA  (STREAM_BASE + 0x04U)
#define STATUS       (STREAM_BASE + 0x08U)
#define INPUT_COUNT  (STREAM_BASE + 0x0CU)
#define OUTPUT_COUNT (STREAM_BASE + 0x10U)
#define INPUT_READY  (1U << 0)
#define OUTPUT_VALID (1U << 1)
#define CHUNK        8U /* safe burst below 16-entry FIFO capacity */
#define POLL_LIMIT   1000000U

static volatile uint32_t *regs;
static volatile uint64_t sink;

static inline uint32_t mmio_read(unsigned int offset)
{
    return regs[offset / 4U];
}

static inline void mmio_write(unsigned int offset, uint32_t value)
{
    regs[offset / 4U] = value;
}

static uint64_t now_ns(void)
{
    struct timespec ts;
    if (clock_gettime(CLOCK_MONOTONIC, &ts) != 0) {
        perror("clock_gettime");
        exit(1);
    }
    return (uint64_t)ts.tv_sec * 1000000000ULL + (uint64_t)ts.tv_nsec;
}

static inline uint32_t decide(uint16_t price)
{
    return price < 10000U ? 1U : (price > 10000U ? 2U : 0U);
}

static void fill_prices(uint16_t *prices, size_t n)
{
    /* Deterministic mix including all three outcomes. */
    for (size_t i = 0; i < n; ++i) {
        switch (i % 8U) {
        case 0: prices[i] = 9950U; break;
        case 1: prices[i] = 10000U; break;
        case 2: prices[i] = 10125U; break;
        default: prices[i] = (uint16_t)(9600U + ((i * 37U) % 801U)); break;
        }
    }
}

static int idle_check(void)
{
    uint32_t s = mmio_read(STATUS);
    uint32_t ic = mmio_read(INPUT_COUNT);
    uint32_t oc = mmio_read(OUTPUT_COUNT);
    if ((s & 0xFU) != INPUT_READY || ic != 0U || oc != 0U) {
        fprintf(stderr, "FPGA not idle: status=0x%08" PRIX32
                        " input_count=%" PRIu32 " output_count=%" PRIu32 "\n", s, ic, oc);
        return -1;
    }
    return 0;
}

/* Transfer a complete burst without status polling on every data word.
 * Assumes exclusive access to the peripheral and an idle FIFO at entry.
 * At most CHUNK (8) prices are outstanding, below the 16-entry depths.
 * It is essential not to exceed the available capacity: a blocked MMIO
 * write/read cannot be interrupted by the software timeout.
 */
static int run_fpga(const uint16_t *prices, size_t n,
                    uint64_t *elapsed, uint64_t *checksum)
{
    if (idle_check()) return -1;
    uint64_t sum = 0;
    uint64_t begin = now_ns();
    for (size_t base = 0; base < n; base += CHUNK) {
        size_t batch = n - base;
        if (batch > CHUNK) batch = CHUNK;

        /* At the end of the previous batch all input items were processed
         * and all outputs were drained, so both FIFOs have free slots.
         * No other process may access this peripheral during the run.
         */
        for (size_t j = 0; j < batch; ++j)
            mmio_write(INPUT_DATA, (uint32_t)prices[base + j]);

        /* Wait until the *entire* batch is visible in output FIFO. This
         * polls only once per burst and guarantees every pop is ready.
         */
        int available = 0;
        for (unsigned int tries = 0; tries < POLL_LIMIT; ++tries) {
            if (mmio_read(OUTPUT_COUNT) >= (uint32_t)batch) {
                available = 1;
                break;
            }
        }
        if (!available) {
            fprintf(stderr, "Timed out waiting for %zu outputs at batch %zu\n",
                    batch, base);
            return -1;
        }

        for (size_t j = 0; j < batch; ++j) {
            size_t i = base + j;
            uint32_t d = mmio_read(OUTPUT_DATA) & 3U;
            uint32_t expected = decide(prices[i]);
            if (d != expected) {
                fprintf(stderr, "FPGA mismatch at %zu: price=%u got=%u expected=%u\n",
                        i, (unsigned)prices[i], (unsigned)d, (unsigned)expected);
                return -1;
            }
            sum += d + 1U;
        }
    }
    *elapsed = now_ns() - begin;
    *checksum = sum;
    return idle_check();
}

/* Same decisions and checksum, with no MMIO; optimized ARM baseline. */
static uint64_t run_arm(const uint16_t *prices, size_t n,
                        unsigned int repetitions, uint64_t *checksum)
{
    uint64_t result = 0;
    uint64_t begin = now_ns();
    for (unsigned int repeat = 0; repeat < repetitions; ++repeat) {
        uint64_t sum = 0;
        for (size_t i = 0; i < n; ++i) {
            uint32_t d = decide(prices[i]);
            sum += d + 1U;
        }
        /* Compiler barrier: measure each repetition, not a hoisted loop. */
        __asm__ __volatile__("" : "+r"(sum) : : "memory");
        result += sum;
    }
    uint64_t elapsed = now_ns() - begin;
    *checksum = result;
    sink = result; /* Prevent the compiler from discarding the result. */
    return elapsed;
}

static int compare_u64(const void *a, const void *b)
{
    uint64_t x = *(const uint64_t *)a, y = *(const uint64_t *)b;
    return (x > y) - (x < y);
}

int main(int argc, char **argv)
{
    static const size_t sizes[] = {64U, 256U, 1024U, 10000U};
    unsigned int fpga_reps = 7U;
    if (argc > 2) {
        fprintf(stderr, "Usage: %s [FPGA repetitions, 1..50]\n", argv[0]);
        return 2;
    }
    if (argc == 2) {
        char *end = NULL;
        errno = 0;
        unsigned long parsed = strtoul(argv[1], &end, 10);
        if (errno || !end || *end != '\0' || parsed < 1UL || parsed > 50UL) {
            fprintf(stderr, "Repetitions must be from 1 through 50\n");
            return 2;
        }
        fpga_reps = (unsigned int)parsed;
    }

    int fd = open("/dev/mem", O_RDWR | O_SYNC);
    if (fd < 0) { perror("open /dev/mem"); return 1; }
    void *map = mmap(NULL, MAP_SIZE, PROT_READ | PROT_WRITE,
                     MAP_SHARED, fd, (off_t)FPGA_LW_BASE);
    if (map == MAP_FAILED) { perror("mmap"); close(fd); return 1; }
    regs = (volatile uint32_t *)map;

    printf("Streaming FPGA burst-MMIO / optimized ARM benchmark\n");
    printf("HPS MMIO base: 0x%08lX, stream offset: 0x%03X, FIFO chunk: %u\n",
           FPGA_LW_BASE, STREAM_BASE, CHUNK);
    printf("Measurement: Linux CPU wall time; NOT internal FPGA cycle latency\n");
    printf("Burst policy: %u writes, wait for count, %u reads; exclusive peripheral access\n", CHUNK, CHUNK);
    printf("ARM repetitions: 10000; FPGA repetitions: %u\n\n", fpga_reps);
    printf("%8s %14s %14s %16s %16s %10s\n",
           "Prices", "ARM ns/price", "FPGA ns/price", "ARM prices/sec",
           "FPGA prices/sec", "FPGA/ARM");

    int rc = 0;
    for (size_t k = 0; k < sizeof(sizes)/sizeof(sizes[0]); ++k) {
        size_t n = sizes[k];
        uint16_t *prices = malloc(n * sizeof(*prices));
        uint64_t *fpga_times = malloc(fpga_reps * sizeof(*fpga_times));
        if (!prices || !fpga_times) { perror("malloc"); free(prices); free(fpga_times); rc = 1; break; }
        fill_prices(prices, n);

        uint64_t arm_sum = 0;
        /* Warm up ARM, then measure over many repetitions to reduce timer noise. */
        run_arm(prices, n, 10U, &arm_sum);
        uint64_t arm_ns = run_arm(prices, n, 10000U, &arm_sum);
        uint64_t expected_sum = arm_sum / 10000U;
        if (arm_sum != expected_sum * 10000U) {
            fprintf(stderr, "ARM checksum invalid\n"); rc = 1;
        }
        for (unsigned int r = 0; r < fpga_reps && !rc; ++r) {
            uint64_t sum = 0;
            if (run_fpga(prices, n, &fpga_times[r], &sum)) { rc = 1; break; }
            if (sum != expected_sum) {
                fprintf(stderr, "Checksum mismatch n=%zu, trial=%u: FPGA=%" PRIu64
                                ", ARM=%" PRIu64 "\n", n, r, sum, expected_sum);
                rc = 1;
                break;
            }
        }
        if (!rc) {
            qsort(fpga_times, fpga_reps, sizeof(*fpga_times), compare_u64);
            uint64_t fpga_median_ns = fpga_times[fpga_reps / 2U];
            double arm_per = (double)arm_ns / (10000.0 * (double)n);
            double fpga_per = (double)fpga_median_ns / (double)n;
            printf("%8zu %14.2f %14.2f %16.0f %16.0f %10.3fx\n",
                   n, arm_per, fpga_per, 1e9 / arm_per, 1e9 / fpga_per,
                   arm_per / fpga_per);
            fflush(stdout);
        }
        free(prices);
        free(fpga_times);
        if (rc) break;
    }
    munmap(map, MAP_SIZE);
    close(fd);
    if (!rc) puts("\nALL BENCHMARK DECISIONS VERIFIED; FPGA FIFO COUNTS RETURN TO ZERO");
    return rc;
}
