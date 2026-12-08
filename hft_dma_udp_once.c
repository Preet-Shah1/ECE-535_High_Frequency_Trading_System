/* One-shot, eight-lane UDP -> Linux DMA -> FPGA -> UDP demonstration.
 * For experimental v8 driver: explicitly ONE transaction per module load.
 * Compile on DE1-SoC: gcc -O2 -Wall -Wextra -std=c99 -o hft_dma_udp_once hft_dma_udp_once.c
 * Input:  SEQ=123,PRICES=9950;10000;10125;9000;11000;10000;9999;10001
 * Output: SEQ=123,DECISIONS=1;0;2;1;2;0;1;2,PROC_NS=123456
 */
#define _POSIX_C_SOURCE 200809L
#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <inttypes.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <time.h>
#include <unistd.h>
#define PORT 5005
#define LANES 8
static uint64_t ns_now(void) {
    struct timespec t;
    if (clock_gettime(CLOCK_MONOTONIC, &t)) { perror("clock_gettime"); exit(1); }
    return (uint64_t)t.tv_sec * 1000000000ULL + (uint64_t)t.tv_nsec;
}
static int parse_request(const char *s, unsigned *seq, uint16_t p[LANES]) {
    const char *cur;
    char *end;
    unsigned long v;
    unsigned i;
    if (strncmp(s, "SEQ=", 4)) return -1;
    cur = s + 4;
    errno = 0;
    v = strtoul(cur, &end, 10);
    if (errno || end == cur || v > 0xffffffffUL || strncmp(end, ",PRICES=", 8)) return -1;
    *seq = (unsigned)v;
    cur = end + 8;
    for (i=0; i<LANES; i++) {
        errno = 0;
        v = strtoul(cur, &end, 10);
        if (errno || cur == end || v > 65535UL) return -1;
        p[i] = (uint16_t)v;
        if (i < LANES-1) {
            if (*end != ';') return -1;
            cur = end + 1;
        } else if (*end != '\0') return -1;
    }
    return 0;
}
static int write_all(int fd, const void *buf, size_t len) {
    const uint8_t *p=buf;
    size_t done=0;
    while (done<len) {
        ssize_t n=write(fd,p+done,len-done);
        if (n<0 && errno==EINTR) continue;
        if (n<=0) return -1;
        done+=(size_t)n;
    }
    return 0;
}
static int run_fpga(const uint16_t prices[LANES], uint16_t decisions[LANES], uint64_t *elapsed) {
    uint8_t in[16], out[16];
    int in_fd=-1, out_fd=-1, ctl_fd=-1;
    unsigned i;
    uint64_t start;
    int ret=-1;
    for(i=0;i<LANES;i++) { in[2*i]=(uint8_t)prices[i]; in[2*i+1]=(uint8_t)(prices[i]>>8); }
    in_fd=open("/dev/hft_dma_in",O_WRONLY);
    out_fd=open("/dev/hft_dma_out",O_RDONLY);
    ctl_fd=open("/dev/hft_dma_ctl",O_WRONLY);
    if(in_fd<0||out_fd<0||ctl_fd<0) { perror("open DMA devices"); goto cleanup; }
    start=ns_now();
    if(write_all(in_fd,in,sizeof(in))<0) { perror("input write");goto cleanup; }
    if(write_all(ctl_fd,"VERIFY\n",7)<0) { perror("VERIFY");goto cleanup; }
    /* The operator must already have issued a successful PROBE after SOF programming. */
    if(write_all(ctl_fd,"RUN\n",4)<0) { perror("RUN");goto cleanup; }
    if(read(out_fd,out,sizeof(out))!=sizeof(out)) { perror("output read");goto cleanup; }
    *elapsed=ns_now()-start;
    for(i=0;i<LANES;i++) {
        decisions[i]=((uint16_t)out[2*i]<<8)|out[2*i+1];
        if(decisions[i]>2) { fprintf(stderr,"Invalid decision in lane %u\n",i);goto cleanup; }
        if(decisions[i] != (prices[i]<10000?1:(prices[i]>10000?2:0))) {
            fprintf(stderr,"Decision mismatch in lane %u\n",i);goto cleanup;
        }
    }
    ret=0;
cleanup:
    if(in_fd>=0) close(in_fd);
    if(out_fd>=0) close(out_fd);
    if(ctl_fd>=0) close(ctl_fd);
    return ret;
}
int main(void) {
    int sock;
    char msg[256], reply[256];
    struct sockaddr_in bindaddr, peer;
    socklen_t peerlen=sizeof(peer);
    ssize_t n;
    unsigned seq=0,i;
    uint16_t prices[LANES],decisions[LANES];
    uint64_t elapsed=0;
    size_t used;
    sock=socket(AF_INET,SOCK_DGRAM,0);
    if(sock<0) {perror("socket");return 1;}
    memset(&bindaddr,0,sizeof(bindaddr));
    bindaddr.sin_family=AF_INET;
    bindaddr.sin_port=htons(PORT);
    bindaddr.sin_addr.s_addr=htonl(INADDR_ANY);
    if(bind(sock,(struct sockaddr*)&bindaddr,sizeof(bindaddr))) {perror("bind");close(sock);return 1;}
    puts("One-shot eight-lane FPGA DMA UDP server ready on port 5005");
    fflush(stdout);
    n=recvfrom(sock,msg,sizeof(msg)-1,0,(struct sockaddr*)&peer,&peerlen);
    if(n<0) {perror("recvfrom");close(sock);return 1;}
    msg[n]='\0';
    if(parse_request(msg,&seq,prices)) {
        snprintf(reply,sizeof(reply),"ERROR=BAD_PACKET");
    } else if(run_fpga(prices,decisions,&elapsed)) {
        snprintf(reply,sizeof(reply),"SEQ=%u,ERROR=DMA_FAILED",seq);
    } else {
        used=(size_t)snprintf(reply,sizeof(reply),"SEQ=%u,DECISIONS=",seq);
        for(i=0;i<LANES;i++) used+=(size_t)snprintf(reply+used,sizeof(reply)-used,"%s%u",i?";":"",decisions[i]);
        snprintf(reply+used,sizeof(reply)-used,",PROC_NS=%" PRIu64,elapsed);
    }
    if(sendto(sock,reply,strlen(reply),0,(struct sockaddr*)&peer,peerlen)<0) perror("sendto");
    puts(reply);
    puts("One-shot server exiting; do not issue a second DMA RUN with this module instance.");
    close(sock);
    return 0;
}
