#include <stdio.h>
#include <stdint.h>
#include <fcntl.h>
#include <unistd.h>
#include <sys/mman.h>

#define FPGA_BASE  0xFF200000UL
#define MAP_SIZE   4096

#define STREAM_BASE  0x100
#define STATUS       (STREAM_BASE + 0x08)
#define INPUT_COUNT  (STREAM_BASE + 0x0C)
#define OUTPUT_COUNT (STREAM_BASE + 0x10)

int main(void)
{
    int fd = open("/dev/mem", O_RDONLY | O_SYNC);

    if (fd < 0) {
        perror("open");
        return 1;
    }

    void *map = mmap(NULL, MAP_SIZE,
                     PROT_READ, MAP_SHARED,
                     fd, FPGA_BASE);

    if (map == MAP_FAILED) {
        perror("mmap");
        close(fd);
        return 1;
    }

    volatile uint32_t *regs = (volatile uint32_t *)map;

    uint32_t status = regs[STATUS / 4];
    uint32_t input_count = regs[INPUT_COUNT / 4];
    uint32_t output_count = regs[OUTPUT_COUNT / 4];

    printf("===== STREAMING FPGA STATUS =====\n");
    printf("STATUS:       0x%08X\n", status);
    printf("Input ready:  %u\n", status & 1u);
    printf("Output valid: %u\n", (status >> 1) & 1u);
    printf("Input full:   %u\n", (status >> 2) & 1u);
    printf("Output full:  %u\n", (status >> 3) & 1u);
    printf("Input count:  %u\n", input_count);
    printf("Output count: %u\n", output_count);

    int ok = ((status & 0xFu) == 1u &&
              input_count == 0 &&
              output_count == 0);

    printf("\n%s\n",
           ok ? "STREAMING STATUS TEST PASSED"
              : "STREAMING STATUS TEST FAILED");

    munmap(map, MAP_SIZE);
    close(fd);
    return ok ? 0 : 1;
}

