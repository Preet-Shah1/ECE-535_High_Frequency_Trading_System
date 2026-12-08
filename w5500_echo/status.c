#include <stdio.h>
#include <stdint.h>
#include <fcntl.h>
#include <unistd.h>
#include <sys/mman.h>
int main(void){int fd=open("/dev/mem",O_RDWR|O_SYNC);if(fd<0){perror("open");return 1;} volatile uint32_t *r=mmap(0,4096,PROT_READ|PROT_WRITE,MAP_SHARED,fd,0xff200000UL);if(r==MAP_FAILED){perror("mmap");return 1;}for(unsigned i=200;i<=203;i++){r[0]=i;__sync_synchronize();usleep(10000);printf("selector %u: 0x%08x (%u)\n",i,r[16],r[16]);}munmap((void*)r,4096);close(fd);return 0;}
