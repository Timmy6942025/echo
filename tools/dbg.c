#include "echo.h"
#include <stdio.h>
#include <math.h>
int main(int argc,char**argv){
    const char *fn = argc>1?argv[1]:"tests/data/source.txt";
    echo_init_tables();
    EchoPredictor p; echo_predictor_init(&p);
    FILE *f=fopen(fn,"rb"); if(!f){perror("fopen");return 1;}
    static unsigned char buf[1<<16]; size_t n; long nb=0;
    double bits=0; long cov=0,hit=0,cov_s=0,hit_s=0,longm=0;
    while((n=fread(buf,1,sizeof(buf),f))>0){
        for(size_t i=0;i<n;i++){
            unsigned char cur=0;
            for(int j=0;j<8;j++){
                int x=(buf[i]>>(7-j))&1;
                uint16_t pr=echo_predictor_predict(&p,j,cur);
                double pp=pr/65536.0, pc=x?pp:1-pp;
                if(pc<1e-9)pc=1e-9;
                bits += -log2(pc); nb++;
                if(p.match_valid){ cov++;
                    int pb=(p.hist[p.match_pos]>>(7-j))&1; if(pb==x) hit++;
                    if(p.match_len>=16) longm++; }
                if(p.match_valid_s){ cov_s++;
                    int pb=(p.hist[p.match_pos_s]>>(7-j))&1; if(pb==x) hit_s++; }
                echo_predictor_update(&p,j,x);
                cur=(cur<<1)|x;
            }
            echo_predictor_end_byte(&p,cur);
            echo_predictor_push_byte(&p,buf[i]);
        }
    }
    printf("%-14s %.2f b/B  A:cov=%.1f%% acc=%.1f%% long=%.1f%%  B:cov=%.1f%% acc=%.1f%%\n",
        fn, bits/nb*8, 100.0*cov/nb, 100.0*hit/(cov?cov:1), 100.0*longm/nb,
        100.0*cov_s/nb, 100.0*hit_s/(cov_s?cov_s:1));
    return 0;
}
