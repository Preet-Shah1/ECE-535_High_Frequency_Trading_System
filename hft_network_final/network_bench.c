#define _POSIX_C_SOURCE 200809L
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <fcntl.h>
#include <unistd.h>
#include <sys/mman.h>
#include <sys/socket.h>
#include <arpa/inet.h>
#include <errno.h>
#define LANES 64
#define BATCHES 1000000u
static uint32_t st[LANES], buy[LANES], sell[LANES];
static volatile uint32_t *r;
static double now(void){struct timespec t; clock_gettime(CLOCK_MONOTONIC,&t);return t.tv_sec+1e-9*t.tv_nsec;}
static uint32_t step(uint32_t x){x^=x<<13;x^=x>>17;return x^(x<<5);}
static void cpu(uint32_t seed){unsigned i,j;for(j=0;j<LANES;j++){st[j]=0x9e3779b9u*(j+1)^seed;buy[j]=sell[j]=0;}for(i=0;i<BATCHES;i++)for(j=0;j<LANES;j++){uint32_t p=st[j]&65535u;buy[j]+=(p<10000u);sell[j]+=(p>10000u);st[j]=step(st[j]);}}
static void wr(unsigned o,uint32_t v){r[o/4]=v;__sync_synchronize();}
static uint32_t rd(unsigned o){uint32_t v=r[o/4];__sync_synchronize();return v;}
static uint32_t select_result(unsigned s){wr(0,s);(void)rd(0);return rd(0x40);}
static int fpga(uint32_t seed,uint32_t *cycles){unsigned j,req=rd(0x10)&1u;double t=now();if((rd(0x30)&1u)!=req)return -1;wr(0,seed);wr(0x10,req^1u);while((rd(0x30)&1u)!=(req^1u)){if(now()-t>2.0)return -1;}*cycles=select_result(128);if(*cycles!=BATCHES)return -1;for(j=0;j<LANES;j++){buy[j]=select_result(j);sell[j]=select_result(64+j);if(buy[j]>BATCHES||sell[j]>BATCHES-buy[j])return -1;}return 0;}
int main(int argc,char **argv){int cpu_only=argc==2&&!strcmp(argv[1],"--cpu-only");int fd=-1,sock;void *m=MAP_FAILED;struct sockaddr_in addr; if(argc>2||(argc==2&&!cpu_only)){fprintf(stderr,"Usage: %s [--cpu-only]\n",argv[0]);return 1;}
if(!cpu_only){fd=open("/dev/mem",O_RDWR|O_SYNC);if(fd<0){perror("open");return 1;}m=mmap(0,4096,PROT_READ|PROT_WRITE,MAP_SHARED,fd,0xff200000UL);if(m==MAP_FAILED){perror("mmap");return 1;}r=m;if(select_result(129)!=0x48465464u){fprintf(stderr,"Wrong FPGA image\n");return 1;}}
sock=socket(AF_INET,SOCK_DGRAM,0);if(sock<0){perror("socket");return 1;}memset(&addr,0,sizeof(addr));addr.sin_family=AF_INET;addr.sin_port=htons(5006);addr.sin_addr.s_addr=htonl(INADDR_ANY);if(bind(sock,(struct sockaddr*)&addr,sizeof(addr))<0){perror("bind");return 1;}puts("Synthetic benchmark UDP server listening on port 5006");fflush(stdout);
for(;;){char in[128],out[1400],mode[8];struct sockaddr_in peer;socklen_t plen=sizeof(peer);unsigned seq,seed,j;int used=0,rc=0;uint32_t cycles=0;ssize_t n=recvfrom(sock,in,sizeof(in)-1,0,(struct sockaddr*)&peer,&plen);if(n<0){if(errno==EINTR)continue;perror("recvfrom");break;}in[n]=0;if(n==(ssize_t)sizeof(in)-1||sscanf(in,"SEQ=%u,MODE=%7[A-Z],SEED=%u%n",&seq,mode,&seed,&used)!=3||used!=n||seed>65535|| (strcmp(mode,"CPU")&&strcmp(mode,"FPGA"))){strcpy(out,"ERROR=BAD_PACKET");}else if(cpu_only&&!strcmp(mode,"FPGA")){snprintf(out,sizeof(out),"SEQ=%u,ERROR=NO_FPGA",seq);}else{double start=now(),elapsed;size_t pos; if(!strcmp(mode,"CPU"))cpu(seed);else rc=fpga(seed,&cycles);elapsed=now()-start;if(rc){snprintf(out,sizeof(out),"SEQ=%u,ERROR=FPGA_STATE",seq);}else{pos=(size_t)snprintf(out,sizeof(out),"%u,%s,%u,%llu,%u",seq,mode,seed,(unsigned long long)(elapsed*1e9+0.5),cycles);for(j=0;j<LANES;j++)pos+=(size_t)snprintf(out+pos,sizeof(out)-pos,",%u,%u",buy[j],sell[j]);}}
if(sendto(sock,out,strlen(out),0,(struct sockaddr*)&peer,plen)<0)perror("sendto");if(rc){fprintf(stderr,"FPGA failure: stopping server\n");break;}}
close(sock);if(m!=MAP_FAILED)munmap(m,4096);if(fd>=0)close(fd);return 0;}
