#include <stdio.h>
#include <stdint.h>
#include <stdlib.h>
#include <fcntl.h>
#include <unistd.h>
#include <sys/mman.h>
#include <time.h>

#define FPGA_BASE  0xFF200000
#define MAP_SIZE   4096
#define CYCLES 0x40

#define PRICE     0x00
#define CONTROL   0x10
#define DECISION  0x20
#define STATUS    0x30

static volatile uint32_t *regs;

static uint32_t read_reg(unsigned offset)
{
    return regs[offset / 4];
}

static void write_reg(unsigned offset, uint32_t value)
{
    regs[offset / 4] = value;
    __sync_synchronize();
}

static int test_price(uint32_t price, unsigned request)
{
    // The previous transaction must be complete.
    uint32_t before = read_reg(STATUS) & 1;

    if (before == request) {
        printf("ERROR: Request toggle not synchronized\n");
        return -1;
    }

    write_reg(PRICE, price);
    write_reg(CONTROL, request);

    // Poll for completion with a software timeout.
    // Note: this cannot prevent a hardware bus stall.
    struct timespec start, now;
    clock_gettime(CLOCK_MONOTONIC, &start);

    while ((read_reg(STATUS) & 1) != request) {
        clock_gettime(CLOCK_MONOTONIC, &now);

        long elapsed_ms =
            (now.tv_sec - start.tv_sec) * 1000 +
            (now.tv_nsec - start.tv_nsec) / 1000000;

        if (elapsed_ms > 1000) {
            printf("TIMEOUT: No FPGA completion\n");
            return -1;
        }
    }

    uint32_t decision = read_reg(DECISION) & 3;
    uint32_t cycles = read_reg(CYCLES);
    double hardware_ns = cycles * 20.0;

    const char *name =
        decision == 1 ? "BUY" :
        decision == 2 ? "SELL" :
        decision == 0 ? "HOLD" : "INVALID";

    printf(
	"Price=%u | Decision=%s (%u) | "
	"Cycles=%u | Hardware=%.0f ns\n",
	price,
	name,
	decision,
	cycles,
	hardware_ns
    );
    return 0;
}

int main(void) {
    int fd = open("/dev/mem", O_RDWR | O_SYNC);
    if (fd < 0) {
        perror("open /dev/mem");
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
    // Read existing FPGA register states.
    unsigned control = read_reg(CONTROL) & 1;
    unsigned status = read_reg(STATUS) & 1;
    printf("Initial control: %u\n", control);
    printf("Initial status: %u\n", status);
    // Make sure previous transaction completed.
    if (control != status) {
        printf("ERROR: Previous transaction incomplete.\n");
        munmap(map, MAP_SIZE);
        close(fd);
        return 1;
    }
    // Toggle relative to current hardware state.
    unsigned request = control ^ 1;
    if (test_price(9950, request) == 0) {
        request ^= 1;
        if (test_price(10000, request) == 0) {
            request ^= 1;
            test_price(10125, request);
        }
    }
    // Clean up resources.
    munmap(map, MAP_SIZE);
    close(fd);
    return 0;
}
