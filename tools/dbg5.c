#include "echo.h"
#include <stdio.h>
#include <math.h>
enum { NOMATCH=0, M1, M2, M4, M8, M16, M32, NBUCK };
int main(int argc,char**argv){
    const char *fn = argc>1?argv[1]:"tests/data/source.txt";
    echo_init_tables();
    EchoPredictor p; echo_predictor_init(&p);
    FILE *f=fopen(fn,"rb"); if(!f){perror("fopen");return 1;}
    static unsigned char buf[1<<16]; size_t n;
    double cost[NBUCK]={0}; long cnt[NBUCK]={0};
    double mc[8][NBUCK]; long mcnt[8][NBUCK];
    for(int i=0;i<8;i++)for(int k=0;k<NBUCK;k++){mc[i][k]=0;mcnt[i][k]=0;}
    while((n=fread(buf,1,sizeof(buf),f))>0){
        for(size_t i=0;i<n;i++){
            unsigned char cur=0;
            for(int j=0;j<8;j++){
                int x=(buf[i]>>(7-j))&1;
                uint16_t pr=echo_predictor_predict(&p,j,cur);
                double pp=pr/65536.0, pc=x?pp:1-pp;
                if(pc<1e-9)pc=1e-9;
                double c=-log2(pc);
                uint32_t ml = p.match_valid ? p.match_len : 0;
                uint32_t ms = p.match_valid_s ? p.match_len_s : 0;
                if(ms>ml) ml=ms;
                int b = ml==0?NOMATCH: ml<2?M1: ml<4?M2: ml<8?M4: ml<16?M8: ml<32?M16: M32;
                cost[b]+=c; cnt[b]++;
                mc[j][b]+=c; mcnt[j][b]++;
                echo_predictor_update(&p,j,x);
                cur=(cur<<1)|x;
            }
            echo_predictor_end_byte(&p,cur);
            echo_predictor_push_byte(&p,buf[i]);
        }
    }
    const char *bn[]={"none","1","2-3","4-7","8-15","16-31","32+"};
    double tot=0; long totc=0;
    printf("%s\n",fn);
    for(int k=0;k<NBUCK;k++){tot+=cost[k];totc+=cnt[k];}
    for(int k=0;k<NBUCK;k++)
        printf("  %-6s %7.1f%% of bits  cost %6.3f b/B  share %5.1f%%\n",
            bn[k], 100.0*cnt[k]/totc, cnt[k]?cost[k]/cnt[k]*8:0, 100.0*cost[k]/tot);
    printf("  TOTAL %.3f b/B\n", tot/totc*8);
    printf("  per-j cost by bucket (b/B):\n");
    for(int j=0;j<8;j++){
        printf("   j=%d ",j);
        for(int k=0;k<NBUCK;k++) printf("%5.2f ", mcnt[j][k]?mc[j][k]/mcnt[j][k]*8:0);
        printf("\n");
    }
    return 0;
}
