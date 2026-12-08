#define _POSIX_C_SOURCE 200809L
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <time.h>
#ifndef CPU_ONLY
#include <fcntl.h>
#include <unistd.h>
#include <sys/mman.h>
#endif
#define LANES 64
#define BATCHES 1000000u
static uint32_t st[LANES], buy[LANES], sell[LANES];
static double now(void){struct timespec t; clock_gettime(CLOCK_MONOTONIC,&t); return t.tv_sec+1e-9*t.tv_nsec;}
static uint32_t step(uint32_t x){x^=x<<13; x^=x>>17; return x^(x<<5);}
static void cpu(uint32_t seed){unsigned i,j; for(j=0;j<LANES;j++){st[j]=0x9e3779b9u*(j+1)^seed; buy[j]=sell[j]=0;}
for(i=0;i<BATCHES;i++) for(j=0;j<LANES;j++){uint32_t p=st[j]&65535u; buy[j]+=(p<10000u); sell[j]+=(p>10000u); st[j]=step(st[j]);}}
#ifndef CPU_ONLY
static volatile uint32_t *r;
static void wr(unsigned o,uint32_t v){r[o/4]=v; __sync_synchronize();}
static uint32_t rd(unsigned o){return r[o/4];}
static uint32_t select_result(unsigned s){wr(0,s); (void)rd(0); return rd(0x40);}
#endif
int main(int argc,char **argv){unsigned j; uint32_t seed=argc>1?(uint32_t)strtoul(argv[1],0,0):12345u; seed &=65535u;
 double n=(double)LANES*BATCHES, t=now(); cpu(seed); double ct=now()-t;
 uint64_t b=0,s=0; for(j=0;j<LANES;j++){b+=buy[j];s+=sell[j];}
 printf("seed=%u decisions=%.0f BUY=%llu SELL=%llu HOLD=%llu\n",seed,n,(unsigned long long)b,(unsigned long long)s,(unsigned long long)((uint64_t)n-b-s));
 printf("CPU: %.6f s, %.3f M decisions/s\n",ct,n/ct/1e6);
#ifndef CPU_ONLY
 int fd=open("/dev/mem",O_RDWR|O_SYNC); if(fd<0){perror("open");return 1;}
 void *m=mmap(0,4096,PROT_READ|PROT_WRITE,MAP_SHARED,fd,0xff200000UL); if(m==MAP_FAILED){perror("mmap");return 1;} r=m;
 if(select_result(129)!=0x48465464u){fprintf(stderr,"Wrong FPGA benchmark image\n");return 1;}
 unsigned req=rd(0x10)&1; if((rd(0x30)&1)!=req){fprintf(stderr,"Previous request incomplete\n");return 1;}
 t=now(); wr(0,seed); wr(0x10,req^1); while((rd(0x30)&1)!=(req^1)){if(now()-t>2){fprintf(stderr,"Timeout\n");return 1;}}
 uint32_t cycles=select_result(128); unsigned errors=0;
 for(j=0;j<LANES;j++){uint32_t fb=select_result(j),fs=select_result(64+j); if(fb!=buy[j]||fs!=sell[j]){printf("Mismatch lane %u: %u/%u expected %u/%u\n",j,fb,fs,buy[j],sell[j]);errors++;}}
 double wall=now()-t; if(errors||cycles!=BATCHES){fprintf(stderr,"FAIL errors=%u cycles=%u\n",errors,cycles);return 1;}
 double ft=cycles/50000000.0; printf("PASS: all 128 per-lane counts match\nFPGA cycles=%u compute=%.6f s rate=%.3f M/s speedup=%.3fx\n",cycles,ft,n/ft/1e6,ct/ft);
 printf("FPGA wall including launch and readback=%.6f s speedup=%.3fx\n",wall,ct/wall); munmap(m,4096);close(fd);
#endif
 return 0;}
