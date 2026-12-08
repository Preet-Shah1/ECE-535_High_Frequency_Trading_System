#include <stdio.h>
#include <stdint.h>
#include <fcntl.h>
#include <unistd.h>
#include <sys/mman.h>

int main(void)
{
    int fd = open("/dev/mem", O_RDWR | O_SYNC);

    if (fd < 0) {
        perror("open");
        return 1;
    }

    volatile uint32_t *r = mmap(
        0, 4096, PROT_READ | PROT_WRITE,
        MAP_SHARED, fd, 0xff200000UL
    );

    if (r == MAP_FAILED) {
        perror("mmap");
        close(fd);
        return 1;
    }

    for (unsigned i = 200; i <= 205; i++) {
        r[0] = i;
        __sync_synchronize();
        usleep(10000);

        uint32_t v = r[16];

        printf("Selector %u: 0x%08x (%u)\n",
               i, v, v);

        if (i == 200) {
            printf("  Version: 0x%02x\n", v & 0xff);
            printf("  Initialized: %u\n", (v >> 8) & 1);
        }

        if (i == 201) {
            printf("  State: %u\n", (v >> 24) & 0xff);
            printf("  Socket status: 0x%02x\n",
                   (v >> 16) & 0xff);
            printf("  Buffer availability: %u\n",
                   v & 0xffff);
        }
    }

    munmap((void *)r, 4096);
    close(fd);
    return 0;
}
