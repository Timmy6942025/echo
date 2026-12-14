/* Measure cost of 12 dependent vs independent random cache-line loads. */
#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <time.h>
#define SZ (1u<<19)
static uint64_t h1(uint64_t k){k*=0x9E3779B97F4A7C15ULL;k^=k>>29;return k;}
int main(int argc,char**argv){
    int nmodel = argc>1?atoi(argv[1]):12;
    size_t n = argc>2?(size_t)strtoul(argv[2],NULL,10):177500;
    int reps = argc>3?atoi(argv[3]):3;
    static uint8_t *t[16];
    for(int k=0;k<nmodel;k++){t[k]=malloc(SZ);if(!t[k])abort();
        for(size_t j=0;j<SZ;j+=64) t[k][j]=(uint8_t)(j*k+5);}
    double best=1e30; volatile uint64_t sink=0;
    for(int r=0;r<reps;r++){
        clock_t t0=clock();
        uint64_t x=12345;
        for(size_t i=0;i<n;i++){
            x=h1(x+i);
            uint64_t s=0;
            for(int k=0;k<nmodel;k++) s+=t[k][x&(SZ-1)];
            sink+=s;
        }
        double secs=(double)(clock()-t0)/CLOCKS_PER_SEC;
        if(secs<best)best=secs;
    }
    printf("%d tables: %.4fs (%.2f Mbyte/s) sink=%llu\n",nmodel,best,n/best/1e6,(unsigned long long)sink);
    return 0;
}
