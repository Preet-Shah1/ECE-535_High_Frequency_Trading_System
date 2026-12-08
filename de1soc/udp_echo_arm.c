#include <stdio.h>
#include <string.h>
#include <unistd.h>
#include <sys/socket.h>
#include <netinet/in.h>

int main(void)
{
    int s = socket(AF_INET, SOCK_DGRAM, 0);
    if (s < 0) {
        perror("socket");
        return 1;
    }

    struct sockaddr_in a, peer;
    memset(&a, 0, sizeof(a));

    a.sin_family = AF_INET;
    a.sin_port = htons(5009);
    a.sin_addr.s_addr = htonl(INADDR_ANY);

    if (bind(s, (struct sockaddr *)&a, sizeof(a)) < 0) {
        perror("bind");
        close(s);
        return 1;
    }

    printf("ARM UDP echo listening on port 5009\n");
    fflush(stdout);

    while (1) {
        unsigned char buf[2048];
        socklen_t len = sizeof(peer);

        ssize_t n = recvfrom(
            s, buf, sizeof(buf), 0,
            (struct sockaddr *)&peer, &len
        );

        if (n < 0) {
            perror("recvfrom");
            break;
        }

        if (sendto(s, buf, n, 0,
            (struct sockaddr *)&peer, len) < 0)
            perror("sendto");
    }

    close(s);
    return 0;
}
