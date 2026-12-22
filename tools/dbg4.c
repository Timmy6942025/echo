#include "echo.h"
#include <stdio.h>
#include <math.h>
static const char *names[] = {"o2","o3","o4","o5","o6","o7","o8","o10","word","sparse","ind","pos4","o0","o1","pref","matchA","matchB","delta"};
int main(int argc,char**argv){
    const char *fn = argc>1?argv[1]:"tests/data/text.txt";
    echo_init_tables();
    EchoPredictor p; echo_predictor_init(&p);
    FILE *f=fopen(fn,"rb"); if(!f){perror("fopen");return 1;}
    static unsigned char buf[1<<16]; size_t n;
    double bits[ECHO_NMODELS]={0}, mixbits=0; long nb=0;
    while((n=fread(buf,1,sizeof(buf),f))>0){
        for(size_t i=0;i<n;i++){
            unsigned char cur=0;
            echo_predictor_begin_byte(&p);
            for(int j=0;j<8;j++){
                int x=(buf[i]>>(7-j))&1;
                uint16_t pi=echo_predictor_predict(&p,j,cur);
                double pm=pi/65536.0, pcm=x?pm:1-pm;
                if(pcm<1e-9)pcm=1e-9;
                mixbits += -log2(pcm);
                for(int k=0;k<ECHO_NMODELS;k++){
                    double pp=p.bs.p12[k]/4096.0, pc=x?pp:1-pp;
                    if(pc<1e-9)pc=1e-9;
                    bits[k] += -log2(pc);
                }
                nb++;
                echo_predictor_update(&p,j,x);
                cur=(cur<<1)|x;
            }
            echo_predictor_end_byte(&p,cur);
            echo_predictor_push_byte(&p,buf[i]);
        }
    }
    printf("%s: %.3f b/B\n", fn, mixbits/nb*8);
    for(int k=0;k<ECHO_NMODELS;k++)
        printf("  %-7s %6.3f b/B\n", k<(int)(sizeof(names)/sizeof(*names))?names[k]:"?", bits[k]/nb*8);
    printf("  %-7s %6.3f b/B\n","MIX", mixbits/nb*8);
    return 0;
}
