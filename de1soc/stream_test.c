#define _POSIX_C_SOURCE 200809L

#include <stdio.h>
#include <stdint.h>
#include <stdlib.h>
#include <fcntl.h>
#include <unistd.h>
#include <time.h>
#include <sys/mman.h>

#define FPGA_BASE   0xFF200000UL
#define MAP_SIZE    4096

#define INPUT_DATA   0x100
#define OUTPUT_DATA  0x104
#define STATUS       0x108
#define INPUT_COUNT  0x10C
#define OUTPUT_COUNT 0x110

static volatile uint32_t *regs;

static uint32_t read_reg(unsigned offset)
{
    uint32_t value = regs[offset / 4];
    __sync_synchronize();
    return value;
}

static void write_reg(unsigned offset, uint32_t value)
{
    __sync_synchronize();
    regs[offset / 4] = value;
    __sync_synchronize();
}

static long long now_ns(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);

    return (long long)ts.tv_sec * 1000000000LL
           + ts.tv_nsec;
}

static const char *decision_name(uint32_t decision)
{
    switch (decision) {
        case 0: return "HOLD";
        case 1: return "BUY";
        case 2: return "SELL";
        default: return "INVALID";
    }
}

int main(void)
{
    const uint16_t prices[3] = {
        9950, 10000, 10125
    };

    const uint32_t expected[3] = {
        1, 0, 2
    };

    int fd = open("/dev/mem", O_RDWR | O_SYNC);

    if (fd < 0) {
        perror("open");
        return 1;
    }

    void *map = mmap(NULL, MAP_SIZE,
                     PROT_READ | PROT_WRITE,
                     MAP_SHARED, fd, FPGA_BASE);

    if (map == MAP_FAILED) {
        perror("mmap");
        close(fd);
        return 1;
    }

    regs = (volatile uint32_t *)map;
    int failed = 0;

    printf("===== FPGA STREAMING HARDWARE TEST =====\n");

    uint32_t status = read_reg(STATUS);

    printf("Initial STATUS: 0x%08X\n", status);
    printf("Initial input count: %u\n",
           read_reg(INPUT_COUNT));
    printf("Initial output count: %u\n",
           read_reg(OUTPUT_COUNT));

    if ((status & 0xFu) != 1u ||
        read_reg(INPUT_COUNT) != 0 ||
        read_reg(OUTPUT_COUNT) != 0) {

        printf("ERROR: Accelerator not idle\n");
        failed = 1;
        goto cleanup;
    }

    // Enqueue all three prices without waiting
    // for individual trading decisions.
    for (int i = 0; i < 3; i++) {

        if (!(read_reg(STATUS) & 1u)) {
            printf("ERROR: Input FIFO not ready\n");
            failed = 1;
            goto cleanup;
        }

        write_reg(INPUT_DATA, prices[i]);

        printf("Sent price: %u\n", prices[i]);
    }

    // Retrieve decisions in FIFO order.
    for (int i = 0; i < 3; i++) {

        long long start = now_ns();

        while (!(read_reg(STATUS) & 2u)) {
            if (now_ns() - start > 1000000000LL) {
                printf("ERROR: Output timeout\n");
                failed = 1;
                goto cleanup;
            }
        }

        uint32_t decision = read_reg(OUTPUT_DATA) & 3u;

        printf("Price=%u | Decision=%s (%u) | %s\n",
               prices[i],
               decision_name(decision),
               decision,
               decision == expected[i] ? "PASS" : "FAIL");

        if (decision != expected[i])
            failed = 1;
    }

    printf("Final input count: %u\n",
           read_reg(INPUT_COUNT));
    printf("Final output count: %u\n",
           read_reg(OUTPUT_COUNT));

    if (read_reg(INPUT_COUNT) != 0 ||
        read_reg(OUTPUT_COUNT) != 0)
        failed = 1;

    printf("\n%s\n",
           failed ? "STREAMING HARDWARE TEST FAILED"
                  : "ALL STREAMING HARDWARE TESTS PASSED");

cleanup:
    munmap(map, MAP_SIZE);
    close(fd);
    return failed ? 1 : 0;
}
