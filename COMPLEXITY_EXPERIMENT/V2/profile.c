/* Batched computation-only replay. Compile with the same options for V1/V2. */
#define _POSIX_C_SOURCE 200809L
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#ifdef PROFILE_V1
#define main baseline_server_main
#include "baseline_arm.c"
#undef main
#define PROCESS cpu
static void reset_state(void)
{
    memset(book, 0, sizeof(book));
    memset(valid, 0, sizeof(valid));
}
#else
#define CORE_ONLY
#include "arm_synthetic_v2.c"
#define PROCESS process_market_data
#define reset_state reset_all
#endif

struct record {
    uint16_t input[8];
    uint16_t expected[8];
};
static volatile uint64_t observed_checksum;

static uint64_t now_ns(void)
{
    struct timespec t;
    if (clock_gettime(CLOCK_MONOTONIC, &t) != 0) {
        perror("clock_gettime");
        exit(1);
    }
    return (uint64_t)t.tv_sec * 1000000000ULL + (uint64_t)t.tv_nsec;
}

static unsigned read_u32(FILE *f)
{
    unsigned char bytes[4];
    if (fread(bytes, 1, 4, f) != 4) exit(1);
    return (unsigned)bytes[0] | ((unsigned)bytes[1] << 8) |
           ((unsigned)bytes[2] << 16) | ((unsigned)bytes[3] << 24);
}

int main(int argc, char **argv)
{
    unsigned prefix, count, total, repeats, r, i, j;
    uint64_t elapsed = 0, checksum = 0;
    uint16_t output[8];
    struct record *rows;
    FILE *f;

    if (argc != 3) {
        fprintf(stderr, "Usage: %s profile_vN.bin repeats\n", argv[0]);
        return 1;
    }
    repeats = (unsigned)strtoul(argv[2], NULL, 10);
    if (repeats == 0 || repeats > 100000) return 1;
    f = fopen(argv[1], "rb");
    if (!f) { perror("fopen"); return 1; }
    prefix = read_u32(f);
    count = read_u32(f);
    if (!count || prefix > 1000 || count > 60000) return 1;
    total = prefix + count;
    rows = calloc(total, sizeof(*rows));
    if (!rows) return 1;
    for (i = 0; i < total; ++i) {
        unsigned char bytes[32];
        if (fread(bytes, 1, 32, f) != 32) return 1;
        for (j = 0; j < 8; ++j) {
            rows[i].input[j] = bytes[2*j] | (bytes[2*j+1] << 8);
            rows[i].expected[j] = bytes[16+2*j] | (bytes[17+2*j] << 8);
        }
    }
    if (fgetc(f) != EOF) return 1;
    fclose(f);

    reset_state();
    for (i = 0; i < total; ++i) {
        PROCESS(rows[i].input, output);
        if (memcmp(output, rows[i].expected, sizeof(output)) != 0) {
            fprintf(stderr, "FAIL: reference vector %u\n", i);
            free(rows);
            return 1;
        }
    }
    printf("PASS: %u computation-only reference vectors\n", total);
    for (r = 0; r < repeats; ++r) {
        uint64_t start;
        reset_state();
        for (i = 0; i < prefix; ++i) PROCESS(rows[i].input, output);
        start = now_ns();
        for (i = prefix; i < total; ++i) {
            PROCESS(rows[i].input, output);
            // Consume all output words so statistical work stays observable.
            for (j = 0; j < 8; ++j) checksum += output[j];
        }
        elapsed += now_ns() - start;
    }
    observed_checksum = checksum;
    printf("Measured calls: %llu\n", (unsigned long long)count * repeats);
    printf("Mean computation + replay/checksum overhead: %.3f ns/call\n",
           (double)elapsed / ((double)count * repeats));
    printf("Checksum: %llu\n", (unsigned long long)observed_checksum);
    free(rows);
    return 0;
}
