/* Isolated academic synthetic packet benchmark only. */
#include <stdio.h>
#include <stdint.h>
#include <string.h>
#include <unistd.h>
#include <sys/socket.h>
#include <arpa/inet.h>
static uint16_t book[4][5]; static unsigned valid[4];
static void cpu(const uint16_t *w,uint16_t *o){unsigned s=w[1]&255,t=w[1]>>8,k=s&3;unsigned bp=t==1?w[2]:book[k][0],ap=t==1?w[3]:book[k][1],bq=t==1?w[4]:book[k][2],aq=t==1?w[5]:book[k][3],lp=w[6],q=w[7];unsigned side=lp<10000?1:lp>10000?2:0, ok=s<4&&(t==1||(t==2&&valid[k]))&&bp&&ap>=bp&&lp;unsigned risk=!ok?1:(!q||q>100)?2:((side==1&&q>aq)||(side==2&&q>bq))?3:0;if(ok){book[k][0]=bp;book[k][1]=ap;book[k][2]=bq;book[k][3]=aq;book[k][4]=lp;valid[k]=1;}o[0]=w[0];o[1]=0x8000|s;o[2]=(risk<<8)|(risk?0:side);o[3]=risk?0:side==1?ap:side==2?bp:0;o[4]=risk||!side?0:q;o[5]=ok?bp:0;o[6]=ok?ap:0;o[7]=ok?lp:0;}
int main(int argc,char **argv) {
 const char *ip=argc>1?argv[1]:"192.168.1.123";
 int s=socket(AF_INET,SOCK_DGRAM,0),i;
 struct sockaddr_in a,p;
 if(s<0){perror("socket");return 1;}
 memset(&a,0,sizeof(a)); a.sin_family=AF_INET; a.sin_port=htons(5007);
 if(inet_pton(AF_INET,ip,&a.sin_addr)!=1){fprintf(stderr,"Invalid bind IP\n");return 1;}
 if(bind(s,(struct sockaddr*)&a,sizeof(a))<0){perror("bind");return 1;}
 printf("Synthetic ARM server %s:5007 (16-byte replies)\n",ip);fflush(stdout);
 for(;;){
  unsigned char in[17],out[16]; uint16_t w[8],o[8]; socklen_t l=sizeof(p);
  ssize_t n=recvfrom(s,in,sizeof(in),0,(struct sockaddr*)&p,&l);
  if(n<0){perror("recvfrom");break;} if(n!=16)continue;
  for(i=0;i<8;i++)w[i]=(uint16_t)(in[2*i]|(in[2*i+1]<<8));
  cpu(w,o);
  for(i=0;i<8;i++){out[2*i]=(unsigned char)o[i];out[2*i+1]=(unsigned char)(o[i]>>8);}
  if(sendto(s,out,sizeof(out),0,(struct sockaddr*)&p,l)!=sizeof(out)){perror("sendto");break;}
 }
 close(s);return 1;
}

