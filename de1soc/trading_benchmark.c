#define _POSIX_C_SOURCE 200809L

#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <string.h>
#include <errno.h>
#include <fcntl.h>
#include <unistd.h>
#include <time.h>
#include <arpa/inet.h>
#include <sys/socket.h>
#include <sys/mman.h>

#define PORT 5005
#define FPGA_BASE 0xFF200000UL
#define MAP_SIZE 4096

#define PRICE_REG    0x00
#define CONTROL_REG  0x10
#define DECISION_REG 0x20
#define STATUS_REG   0x30

static volatile uint32_t *regs = NULL;

static long long time_ns(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);

    return (long long)t.tv_sec * 1000000000LL
         + t.tv_nsec;
}

static uint32_t reg_read(unsigned offset)
{
    uint32_t v = regs[offset / 4];
    __sync_synchronize();
    return v;
}

static void reg_write(unsigned offset, uint32_t value)
{
    __sync_synchronize();
    regs[offset / 4] = value;
    __sync_synchronize();
}

static uint32_t arm_decision(uint16_t price)
{
    if (price < 10000) return 1;
    if (price > 10000) return 2;
    return 0;
}

static int fpga_decision(uint16_t price,
                         uint32_t *decision)
{
    unsigned control = reg_read(CONTROL_REG) & 1u;
    unsigned status = reg_read(STATUS_REG) & 1u;

    if (control != status)
        return -1;

    unsigned request = control ^ 1u;

    reg_write(PRICE_REG, price);
    reg_write(CONTROL_REG, request);

    long long start = time_ns();

    while ((reg_read(STATUS_REG) & 1u) != request) {
        if (time_ns() - start > 1000000000LL)
            return -2;
    }

    *decision = reg_read(DECISION_REG) & 3u;
    return 0;
}

static const char *decision_text(uint32_t d)
{
    switch (d) {
        case 0: return "HOLD";
        case 1: return "BUY";
        case 2: return "SELL";
        default: return "INVALID";
    }
}

int main(int argc, char **argv)
{
    if (argc != 2 ||
        (strcmp(argv[1], "arm") != 0 &&
         strcmp(argv[1], "fpga") != 0)) {
        fprintf(stderr,
                "Usage: %s arm|fpga\n", argv[0]);
        return 1;
    }

    int use_fpga = strcmp(argv[1], "fpga") == 0;
    int memfd = -1;
    void *map = MAP_FAILED;

    if (use_fpga) {
        memfd = open("/dev/mem", O_RDWR | O_SYNC);
        if (memfd < 0) {
            perror("/dev/mem");
            return 1;
        }

        map = mmap(NULL, MAP_SIZE,
                   PROT_READ | PROT_WRITE,
                   MAP_SHARED, memfd, FPGA_BASE);

        if (map == MAP_FAILED) {
            perror("mmap");
            close(memfd);
            return 1;
        }

        regs = (volatile uint32_t *)map;

        printf("FPGA control=%u status=%u\n",
               reg_read(CONTROL_REG) & 1u,
               reg_read(STATUS_REG) & 1u);

        if ((reg_read(CONTROL_REG) & 1u) !=
            (reg_read(STATUS_REG) & 1u)) {
            fprintf(stderr, "FPGA handshake not idle\n");
            munmap(map, MAP_SIZE);
            close(memfd);
            return 1;
        }
    }

    int sock = socket(AF_INET, SOCK_DGRAM, 0);
    if (sock < 0) {
        perror("socket");
        return 1;
    }

    struct sockaddr_in server;
    memset(&server, 0, sizeof(server));

    server.sin_family = AF_INET;
    server.sin_port = htons(PORT);
    server.sin_addr.s_addr = htonl(INADDR_ANY);

    if (bind(sock, (struct sockaddr *)&server,
             sizeof(server)) < 0) {
        perror("bind");
        close(sock);
        return 1;
    }

    printf("Benchmark mode: %s\n", argv[1]);
    printf("Listening on UDP port %d\n", PORT);
    fflush(stdout);

    unsigned long packets = 0;

    while (1) {
        char buffer[256];
        char response[256];

        struct sockaddr_in client;
        memset(&client, 0, sizeof(client));
        socklen_t client_len = sizeof(client);

        ssize_t n = recvfrom(
            sock, buffer, sizeof(buffer) - 1, 0,
            (struct sockaddr *)&client, &client_len
        );

        if (n < 0) {
            if (errno == EINTR) continue;
            perror("recvfrom");
            break;
        }

        buffer[n] = '\0';

        unsigned seq = 0, price = 0;
        int consumed = 0;

        if (sscanf(buffer, "SEQ=%u,PRICE=%u%n",
                   &seq, &price, &consumed) != 2 ||
            consumed == 0 ||
            buffer[consumed] != '\0' ||
            price > 65535u) {
            snprintf(response, sizeof(response),
                     "ERROR=BAD_PACKET");
        } else {
            uint32_t decision = 0;

            long long start = time_ns();
            int rc = 0;

            if (use_fpga) {
                rc = fpga_decision((uint16_t)price,
                                   &decision);
            } else {
                decision = arm_decision((uint16_t)price);
            }

            long long elapsed = time_ns() - start;

            if (rc != 0) {
                snprintf(response, sizeof(response),
                         "SEQ=%u,ERROR=FPGA_%s",
                         seq, rc == -2 ? "TIMEOUT" : "STATE");

                sendto(sock, response, strlen(response), 0,
                       (struct sockaddr *)&client, client_len);

                fprintf(stderr,
                        "FPGA error %d; stopping\n", rc);
                break;
            }

            snprintf(response, sizeof(response),
                     "SEQ=%u,DECISION=%s,PROC_NS=%lld",
                     seq, decision_text(decision),
                     elapsed);

            packets++;

            if (packets % 100 == 0) {
                printf("%lu packets processed\n", packets);
                fflush(stdout);
            }
        }

        if (sendto(sock, response, strlen(response), 0,
                   (struct sockaddr *)&client,
                   client_len) < 0) {
            perror("sendto");
        }
    }

    close(sock);

    if (map != MAP_FAILED) munmap(map, MAP_SIZE);
    if (memfd >= 0) close(memfd);

    return 0;
}

