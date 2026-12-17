/* Academic synthetic market-data benchmark: no live exchange connectivity. */
#define _POSIX_C_SOURCE 200809L
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#ifndef CORE_ONLY
#include <unistd.h>
#include <sys/socket.h>
#include <arpa/inet.h>
#endif

#define STREAMS 4
#define WINDOW 32

static uint16_t book[STREAMS][4];
static unsigned valid[STREAMS];
static uint16_t history[STREAMS][WINDOW];

void reset_all(void)
{
    memset(book, 0, sizeof(book));
    memset(valid, 0, sizeof(valid));
    memset(history, 0, sizeof(history));
}

/* V3 synthetic response: sequence, tag, original validation status,
 * mean, min, max, weighted mean, population variance scaled by 2^16.
 * Weights are 3 for the newest 16 samples and 1 for the oldest 16. */
void process_market_data(const uint16_t *input, uint16_t *output)
{
    unsigned symbol = input[1] & 0xff;
    unsigned type = input[1] >> 8;
    unsigned slot = symbol & 3;
    unsigned bid = type == 1 ? input[2] : book[slot][0];
    unsigned ask = type == 1 ? input[3] : book[slot][1];
    unsigned bid_qty = type == 1 ? input[4] : book[slot][2];
    unsigned ask_qty = type == 1 ? input[5] : book[slot][3];
    unsigned sample = input[6];
    unsigned qty = input[7];
    unsigned side = 0;
    unsigned risk = 0;
    unsigned market_ok;
    unsigned i;

    memset(output, 0, 8 * sizeof(*output));
    output[0] = input[0];
    output[1] = 0x8000 | symbol;

    /* A reserved type-0 command resets one simulated stream. */
    if (type == 0 && symbol < STREAMS) {
        memset(book[slot], 0, sizeof(book[slot]));
        memset(history[slot], 0, sizeof(history[slot]));
        valid[slot] = 0;
        output[2] = 0x8000;
        return;
    }

    market_ok = symbol < STREAMS &&
        (type == 1 || (type == 2 && valid[slot])) &&
        bid != 0 && ask >= bid && sample != 0;

    if (sample < 10000) {
        side = 1;
    } else if (sample > 10000) {
        side = 2;
    }

    if (!market_ok) {
        risk = 1;
    } else if (qty == 0 || qty > 100) {
        risk = 2;
    } else if ((side == 1 && qty > ask_qty) ||
               (side == 2 && qty > bid_qty)) {
        risk = 3;
    }

    output[2] = (risk << 8) | (risk ? 0 : side);
    if (market_ok) {
        uint32_t sum = 0, weighted = 0;
        uint64_t sumsq = 0;
        uint16_t minimum = UINT16_MAX;
        uint16_t maximum = 0;

        if (!valid[slot]) {
            for (i = 0; i < WINDOW; ++i) {
                history[slot][i] = (uint16_t)sample;
            }
        } else {
            for (i = WINDOW - 1; i > 0; --i) {
                history[slot][i] = history[slot][i - 1];
            }
            history[slot][0] = (uint16_t)sample;
        }

        book[slot][0] = bid;
        book[slot][1] = ask;
        book[slot][2] = bid_qty;
        book[slot][3] = ask_qty;
        valid[slot] = 1;

        for (i = 0; i < WINDOW; ++i) {
            uint16_t value = history[slot][i];
            sum += value;
            sumsq += (uint32_t)value * (uint32_t)value;
            weighted += (uint32_t)value * (i < 16 ? 3u : 1u);
            if (value < minimum) minimum = value;
            if (value > maximum) maximum = value;
        }
        output[3] = (uint16_t)(sum / WINDOW);
        output[4] = minimum;
        output[5] = maximum;
        output[6] = (uint16_t)(weighted / 64u);
        output[7] = (uint16_t)(((sumsq << 5) - (uint64_t)sum * sum) >> 26);
    }
}

#ifndef CORE_ONLY
int main(int argc, char **argv)
{
    const char *ip = argc > 1 ? argv[1] : "192.168.1.123";
    struct sockaddr_in server, peer;
    int sock = socket(AF_INET, SOCK_DGRAM, 0);
    unsigned i;

    if (sock < 0) {
        perror("socket");
        return 1;
    }
    memset(&server, 0, sizeof(server));
    server.sin_family = AF_INET;
    server.sin_port = htons(5007);
    if (inet_pton(AF_INET, ip, &server.sin_addr) != 1) {
        fprintf(stderr, "Invalid bind IP\n");
        close(sock);
        return 1;
    }
    if (bind(sock, (struct sockaddr *)&server, sizeof(server)) < 0) {
        perror("bind");
        close(sock);
        return 1;
    }
    printf("Synthetic V3 ARM server %s:5007 (16-byte statistical replies)\n", ip);
    fflush(stdout);

    for (;;) {
        unsigned char rx[17], tx[16];
        uint16_t input[8], output[8];
        socklen_t peer_len = sizeof(peer);
        ssize_t n = recvfrom(sock, rx, sizeof(rx), 0,
                             (struct sockaddr *)&peer, &peer_len);
        if (n < 0) {
            perror("recvfrom");
            break;
        }
        if (n != 16) continue;
        for (i = 0; i < 8; ++i) {
            input[i] = (uint16_t)(rx[2*i] | (rx[2*i + 1] << 8));
        }
        process_market_data(input, output);
        for (i = 0; i < 8; ++i) {
            tx[2*i] = (unsigned char)output[i];
            tx[2*i + 1] = (unsigned char)(output[i] >> 8);
        }
        if (sendto(sock, tx, sizeof(tx), 0,
                   (struct sockaddr *)&peer, peer_len) != (ssize_t)sizeof(tx)) {
            perror("sendto");
            break;
        }
    }
    close(sock);
    return 1;
}
#endif
