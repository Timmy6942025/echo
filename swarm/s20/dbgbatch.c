#include "proto.h"
#include <stdio.h>
#include <string.h>
int main(void){
  echo_init_tables();
  uint8_t p[3][4]={{1,2,3,4},{5,6,7,8},{9,10,11,12}};
  size_t cl[3]={4,4,4}, pl[3]={4,4,4};
  const uint8_t *pv[3]={p[0],p[1],p[2]};
  EchoBuf b; echo_buf_init(&b);
  EchoStatus s=echo_lite_batch_frame(pv,cl,pl,3,0,0,&b);
  printf("frame st=%d len=%zu hdr=%02x\n",s,b.len,b.data[0]);
  for(size_t i=0;i<b.len;i++)printf(" %02x",b.data[i]);printf("\n");
  const uint8_t *q[3];size_t qc[3],qp[3],k=0,u=0;
  s=echo_lite_batch_unframe(b.data,b.len,q,qc,qp,&k,&u);
  printf("unframe st=%d k=%zu used=%zu\n",s,k,u);
  return 0;
}
