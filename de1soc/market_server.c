#define _POSIX_C_SOURCE 200809L
#include <stdio.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <fcntl.h>
#include <sys/mman.h>
#include <sys/socket.h>
#include <arpa/inet.h>
#include <time.h>
static volatile uint32_t *r;
static uint16_t book[4][5]; static unsigned valid[4];
static uint64_t ns(void){struct timespec t;clock_gettime(CLOCK_MONOTONIC,&t);return (uint64_t)t.tv_sec*1000000000ull+t.tv_nsec;}
static void wr(unsigned o,uint32_t v){r[o/4]=v;__sync_synchronize();}
static uint32_t rd(unsigned o){uint32_t v=r[o/4];__sync_synchronize();return v;}
static uint32_t sel(unsigned v){wr(0,v);(void)rd(0);return rd(0x40);}
static int push(uint16_t w){unsigned t=rd(0x10)&1;uint64_t start=ns();if((rd(0x30)&1)!=t)return -1;wr(0,w);(void)rd(0);wr(0x10,t^1);while((rd(0x30)&1)!=(t^1)){if(ns()-start>1000000000ull)return -1;}return 0;}
static int hw(const uint16_t *w,uint16_t *o){unsigned i;uint32_t v;if(push(65535))return -1;for(i=0;i<8;i++)if(push(w[i]))return -1;for(i=0;i<4;i++){v=sel(130+i);o[2*i]=v;o[2*i+1]=v>>16;}return 0;}
static void cpu(const uint16_t *w,uint16_t *o){unsigned s=w[1]&255,t=w[1]>>8,k=s&3;unsigned bp=t==1?w[2]:book[k][0],ap=t==1?w[3]:book[k][1],bq=t==1?w[4]:book[k][2],aq=t==1?w[5]:book[k][3],lp=w[6],q=w[7];unsigned side=lp<10000?1:lp>10000?2:0, ok=s<4&&(t==1||(t==2&&valid[k]))&&bp&&ap>=bp&&lp;unsigned risk=!ok?1:(!q||q>100)?2:((side==1&&q>aq)||(side==2&&q>bq))?3:0;if(ok){book[k][0]=bp;book[k][1]=ap;book[k][2]=bq;book[k][3]=aq;book[k][4]=lp;valid[k]=1;}o[0]=w[0];o[1]=0x8000|s;o[2]=(risk<<8)|(risk?0:side);o[3]=risk?0:side==1?ap:side==2?bp:0;o[4]=risk||!side?0:q;o[5]=ok?bp:0;o[6]=ok?ap:0;o[7]=ok?lp:0;}
int main(int argc,char **argv){int fp,fd=-1,s,i;struct sockaddr_in a,p;void *map=MAP_FAILED;if(argc!=2||(strcmp(argv[1],"arm")&&strcmp(argv[1],"fpga"))){fprintf(stderr,"usage: %s arm|fpga\n",argv[0]);return 1;}fp=!strcmp(argv[1],"fpga");if(fp){fd=open("/dev/mem",O_RDWR|O_SYNC);if(fd<0){perror("open");return 1;}map=mmap(NULL,4096,PROT_READ|PROT_WRITE,MAP_SHARED,fd,0xff200000UL);if(map==MAP_FAILED){perror("mmap");return 1;}r=map;if(sel(134)!=0x4d4b5431){fprintf(stderr,"Wrong FPGA image\n");return 1;}}
s=socket(AF_INET,SOCK_DGRAM,0);if(s<0){perror("socket");return 1;}memset(&a,0,sizeof(a));a.sin_family=AF_INET;a.sin_port=htons(fp?5008:5007);a.sin_addr.s_addr=htonl(INADDR_ANY);if(bind(s,(struct sockaddr*)&a,sizeof(a))){perror("bind");return 1;}printf("Market %s server port %d\n",argv[1],fp?5008:5007);fflush(stdout);
for(;;){unsigned char in[17],out[24];uint16_t w[8],o[8];uint64_t start,dt;socklen_t l=sizeof(p);ssize_t n=recvfrom(s,in,sizeof(in),0,(struct sockaddr*)&p,&l);if(n<0){perror("recvfrom");break;}if(n!=16)continue;for(i=0;i<8;i++)w[i]=(uint16_t)(in[2*i]|(in[2*i+1]<<8));start=ns();if(fp){if(hw(w,o)){fprintf(stderr,"FPGA handshake failed; stop\n");break;}}else cpu(w,o);dt=ns()-start;for(i=0;i<8;i++){out[2*i]=o[i];out[2*i+1]=o[i]>>8;}for(i=0;i<8;i++)out[16+i]=(unsigned char)(dt>>(8*i));if(sendto(s,out,sizeof(out),0,(struct sockaddr*)&p,l)<0)perror("sendto");}close(s);if(fp){munmap(map,4096);close(fd);}return 0;}
