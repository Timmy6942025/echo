/* Agent 21 — Echo in-process encode throughput + exact compressed sizes.
 * gcc -O3 -march=native -std=c11 -I/home/timmy/echo -o echo_tp echo_tp.c \
 *   /home/timmy/echo/echo.c -lm
 */
#define _POSIX_C_SOURCE 200809L
#include "echo.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

static const char *C[10] = {"telemetry.txt","tele2.txt","logs.txt","json.txt","csv.txt",
                            "text.txt","source.txt","english.txt","binary.bin","random.bin"};
static double now_s(void){struct timespec t;clock_gettime(CLOCK_MONOTONIC,&t);return (double)t.tv_sec+(double)t.tv_nsec*1e-9;}
static double med(double *v,int n){for(int i=0;i<n;i++)for(int j=i+1;j<n;j++)if(v[j]<v[i]){double t=v[i];v[i]=v[j];v[j]=t;}return v[n/2];}

int main(int argc,char**argv){
  const char*dir=argc>1?argv[1]:"/home/timmy/echo";
  echo_init_tables();
  printf("corpus,raw_bytes,bytes_with_header,mb_per_s,mb_per_s_max\n");
  for(int k=0;k<10;k++){
    char p[1024];snprintf(p,sizeof(p),"%s/%s",dir,C[k]);
    FILE*f=fopen(p,"rb");if(!f)continue;
    fseek(f,0,SEEK_END);long sz=ftell(f);fseek(f,0,SEEK_SET);
    uint8_t*in=malloc((size_t)sz);if(fread(in,1,(size_t)sz,f)!=(size_t)sz){fclose(f);free(in);continue;}
    fclose(f);
    EchoPredictor pe,pd;echo_predictor_init(&pe);echo_predictor_init(&pd);
    size_t cl=0;uint8_t*enc=echo_encode(in,(size_t)sz,&cl,&pe);
    size_t dl=0;uint8_t*dec=echo_decode(enc,cl,&dl,&pd,(size_t)sz);
    int ok=dec&&dl==(size_t)sz&&memcmp(dec,in,(size_t)sz)==0;
    free(dec);free(enc);
    /* fresh predictor per trial so each rep is an independent full encode */
    double tr[3],mx[3];
    for(int t=0;t<3;t++){
      echo_predictor_init(&pe);
      double a=now_s();
      uint8_t*e=echo_encode(in,(size_t)sz,&cl,&pe);
      double b=now_s();
      free(e);echo_predictor_free(&pe);
      tr[t]=(double)sz/(b-a)/1e6;mx[t]=tr[t];
    }
    double m=med(tr,3), best=tr[0];for(int t=1;t<3;t++)if(tr[t]>best)best=tr[t];
    printf("%s,%zu,%zu,%.3f,%.3f\n",C[k],(size_t)sz,cl+8,m,best);
    fprintf(stderr,"%s: enc=%zu ok=%d %.2f MB/s\n",C[k],cl+8,ok,m);
    free(in);
  }
  return 0;
}
