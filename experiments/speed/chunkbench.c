/* Measure ratio loss from splitting input into independently coded blocks. */
#include "echo.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
int main(int argc,char**argv){
    int nb=argc>2?atoi(argv[2]):4;
    FILE*f=fopen(argv[1],"rb");fseek(f,0,SEEK_END);long n=ftell(f);fseek(f,0,SEEK_SET);
    uint8_t*d=malloc(n);fread(d,1,n,f);fclose(f);
    echo_init_tables();
    size_t full=0,fullt=0;
    { EchoPredictor p; echo_predictor_init(&p); echo_predictor_set_profile(&p,0);
      uint8_t*e=echo_encode(d,n,&full,&p); free(e); echo_predictor_free(&p); }
    printf("%s n=%ld full=%zu",argv[1],n,full);
    for(int b=2;b<=nb;b++){
        size_t total=8*b; /* each block gets no extra header in this test */
        for(int k=0;k<b;k++){
            size_t off=(size_t)n*k/b, len=(size_t)n*(k+1)/b-off;
            EchoPredictor p; echo_predictor_init(&p); echo_predictor_set_profile(&p,0);
            size_t l=0; uint8_t*e=echo_encode(d+off,len,&l,&p); free(e); echo_predictor_free(&p);
            total+=l;
        }
        printf(" b%d=%zu(+%.2f%%)",b,total,100.0*(double)(total-full)/full);
    }
    printf("\n"); free(d); return 0;
}
