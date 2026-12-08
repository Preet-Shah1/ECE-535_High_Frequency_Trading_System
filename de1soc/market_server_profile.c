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
#define FAST 0x100u

static uint64_t tw=0, tp=0, tr=0;
static unsigned count=0;

static int hw(const uint16_t *w, uint16_t *o)
{
    volatile uint32_t *m = r + FAST/4;
    uint32_t status;
    uint32_t a, b, c, d;
    uint64_t deadline = 0;

    a = (uint32_t)w[0] | ((uint32_t)w[1] << 16);
    b = (uint32_t)w[2] | ((uint32_t)w[3] << 16);
    c = (uint32_t)w[4] | ((uint32_t)w[5] << 16);
    d = (uint32_t)w[6] | ((uint32_t)w[7] << 16);

    uint64_t t0=ns();
    m[0] = a;
    m[1] = b;
    m[2] = c;

    __sync_synchronize();

    m[3] = d;

    __sync_synchronize();

    uint64_t t1=ns();
    status = m[4];

    if (status & 1u)
        deadline = ns() + 1000000000ull;

    while (status & 1u) {
        if (status & 2u)
            return -1;

        if (ns() > deadline)
            return -1;

        status = m[4];
    }

    if (status & 2u)
        return -1;

    __sync_synchronize();

    uint64_t t2=ns();
    a = m[0];
    b = m[1];
    c = m[2];
    d = m[3];

    __sync_synchronize();

    uint64_t t3=ns();

    tw += t1-t0;
    tp += t2-t1;
    tr += t3-t2;

    if (++count % 1000 == 0) {
        fprintf(stderr,
          "PROFILE n=%u write=%.1f ns "
          "poll=%.1f ns read=%.1f ns\n",
          count,
          (double)tw/count,
          (double)tp/count,
          (double)tr/count);
    }

    o[0] = a;
    o[1] = a >> 16;
    o[2] = b;
    o[3] = b >> 16;
    o[4] = c;
    o[5] = c >> 16;
    o[6] = d;
    o[7] = d >> 16;

    return 0;
}
static void cpu(const uint16_t *w,uint16_t *o){unsigned s=w[1]&255,t=w[1]>>8,k=s&3;unsigned bp=t==1?w[2]:book[k][0],ap=t==1?w[3]:book[k][1],bq=t==1?w[4]:book[k][2],aq=t==1?w[5]:book[k][3],lp=w[6],q=w[7];unsigned side=lp<10000?1:lp>10000?2:0, ok=s<4&&(t==1||(t==2&&valid[k]))&&bp&&ap>=bp&&lp;unsigned risk=!ok?1:(!q||q>100)?2:((side==1&&q>aq)||(side==2&&q>bq))?3:0;if(ok){book[k][0]=bp;book[k][1]=ap;book[k][2]=bq;book[k][3]=aq;book[k][4]=lp;valid[k]=1;}o[0]=w[0];o[1]=0x8000|s;o[2]=(risk<<8)|(risk?0:side);o[3]=risk?0:side==1?ap:side==2?bp:0;o[4]=risk||!side?0:q;o[5]=ok?bp:0;o[6]=ok?ap:0;o[7]=ok?lp:0;}
int main(int argc,char **argv){int fp,fd=-1,s,i;struct sockaddr_in a,p;void *map=MAP_FAILED;if(argc!=2||(strcmp(argv[1],"arm")&&strcmp(argv[1],"fpga"))){fprintf(stderr,"usage: %s arm|fpga\n",argv[0]);return 1;}fp=!strcmp(argv[1],"fpga");if(fp){fd=open("/dev/mem",O_RDWR|O_SYNC);if(fd<0){perror("open");return 1;}map=mmap(NULL,4096,PROT_READ|PROT_WRITE,MAP_SHARED,fd,0xff200000UL);if(map==MAP_FAILED){perror("mmap");return 1;}r=map;if(rd(FAST+24)!=0x4d4b5432){fprintf(stderr,"Wrong FPGA image\n");return 1;}}
s=socket(AF_INET,SOCK_DGRAM,0);if(s<0){perror("socket");return 1;}memset(&a,0,sizeof(a));a.sin_family=AF_INET;a.sin_port=htons(fp?5008:5007);a.sin_addr.s_addr=htonl(INADDR_ANY);if(bind(s,(struct sockaddr*)&a,sizeof(a))){perror("bind");return 1;}printf("Fast market %s server port %d\n",argv[1],fp?5008:5007);fflush(stdout);
for(;;){unsigned char in[17],out[24];uint16_t w[8],o[8];uint64_t start,dt;socklen_t l=sizeof(p);ssize_t n=recvfrom(s,in,sizeof(in),0,(struct sockaddr*)&p,&l);if(n<0){perror("recvfrom");break;}if(n!=16)continue;for(i=0;i<8;i++)w[i]=(uint16_t)(in[2*i]|(in[2*i+1]<<8));start=ns();if(fp){if(hw(w,o)){fprintf(stderr,"FPGA handshake failed; stop\n");break;}}else cpu(w,o);dt=ns()-start;for(i=0;i<8;i++){out[2*i]=o[i];out[2*i+1]=o[i]>>8;}for(i=0;i<8;i++)out[16+i]=(unsigned char)(dt>>(8*i));if(sendto(s,out,sizeof(out),0,(struct sockaddr*)&p,l)<0)perror("sendto");}close(s);if(fp){munmap(map,4096);close(fd);}return 0;}
