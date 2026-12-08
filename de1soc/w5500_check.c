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
        NULL, 4096,
        PROT_READ | PROT_WRITE,
        MAP_SHARED, fd, 0xff200000UL
    );

    if (r == MAP_FAILED) {
        perror("mmap");
        close(fd);
        return 1;
    }

    r[0] = 200;
    __sync_synchronize();

    usleep(200000);

    uint32_t v = r[0x40 / 4];

    printf("Raw result: 0x%08x\n", v);
    printf("Done: %u\n", (v >> 8) & 1);
    printf("W5500 version: 0x%02x\n", v & 255);

    if ((v & 511) == 0x104)
        printf("PASS: W5500 detected!\n");
    else
        printf("FAIL: Check SPI communication\n");

    munmap((void *)r, 4096);
    close(fd);
    return 0;
}
