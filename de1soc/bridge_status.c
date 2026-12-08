#include <stdio.h>
#include <stdint.h>
#include <fcntl.h>
#include <sys/mman.h>
#include <unistd.h>

#define BRIDGE_RESET 0xFFD0501C
#define L3_REMAP     0xFF800000

int read_register(int fd, off_t address, uint32_t *value)
{
    long page_size = sysconf(_SC_PAGESIZE);
    off_t base = address & ~((off_t)page_size - 1);
    off_t offset = address - base;

    void *map = mmap(NULL, page_size, PROT_READ,
                     MAP_SHARED, fd, base);

    if (map == MAP_FAILED) {
        perror("mmap");
        return -1;
    }

    volatile uint32_t *reg =
        (volatile uint32_t *)((char *)map + offset);

    *value = *reg;
    munmap(map, page_size);

    return 0;
}

int main(void)
{
    int fd = open("/dev/mem", O_RDONLY | O_SYNC);
    if (fd < 0) {
        perror("/dev/mem");
        return 1;
    }

    uint32_t reset, remap;

    if (read_register(fd, BRIDGE_RESET, &reset) ||
        read_register(fd, L3_REMAP, &remap)) {
        close(fd);
        return 1;
    }

    printf("Bridge Reset: 0x%08X\n", reset);
    printf("L3 Remap:     0x%08X\n", remap);

    printf("Lightweight bridge reset: %s\n",
           (reset & (1u << 1)) ? "ASSERTED" : "RELEASED");

    printf("Lightweight remap bit: %s\n",
           (remap & (1u << 4)) ? "SET" : "CLEAR");

    close(fd);
    return 0;
}

