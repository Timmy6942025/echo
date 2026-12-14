#include "echo.h"
#include <stdio.h>
#include <stdlib.h>
int main(void){
    echo_init_tables();
    srand(12345);
    long cases=0, fails=0;
    for(int trial=0; trial<400000; trial++){
        int n = 1 + rand()%200;
        uint16_t probs[200]; int bits[200];
        for(int i=0;i<n;i++){
            /* exercise full probability range including extremes */
            int mode = rand()%5;
            int p;
            if(mode==0) p = 1 + rand()%65534;
            else if(mode==1) p = 1 + rand()%64;
            else if(mode==2) p = 65535 - rand()%64;
            else if(mode==3) p = 30000 + rand()%7000;
            else p = 2000 + rand()%7000;
            probs[i]=(uint16_t)p; bits[i]=rand()&1;
        }
        EchoEncoder e; echo_enc_init(&e);
        for(int i=0;i<n;i++) echo_enc_bit(&e, probs[i], bits[i]);
        echo_enc_flush(&e);
        EchoDecoder d; echo_dec_init(&d, e.bw.data, e.bw.len);
        int bad=0;
        for(int i=0;i<n;i++){
            int b = echo_dec_bit(&d, probs[i]);
            if(b!=bits[i]){ bad=1; break; }
        }
        cases++;
        if(bad){ fails++; if(fails<5) printf("FAIL trial=%d n=%d\n",trial,n); }
        echo_enc_free(&e);
    }
    printf("coder tests: %ld cases, %ld failures\n", cases, fails);
    return fails?1:0;
}
