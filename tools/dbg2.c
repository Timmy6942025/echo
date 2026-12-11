#include "echo.h"
#include <stdio.h>
#include <math.h>
static void test(const char *name, uint16_t p, int bit, int n){
    EchoEncoder e; echo_enc_init(&e);
    for(int i=0;i<n;i++) echo_enc_bit(&e,p,bit);
    echo_enc_flush(&e);
    double pp = bit ? p/65536.0 : 1.0-p/65536.0;
    double theo = -log2(pp)*n/8.0;
    printf("%-18s p=%5u bit=%d n=%d bytes=%zu theo=%.0f ratio=%.2f\n",
           name,p,bit,n,e.bw.len,theo,e.bw.len/(theo>1?theo:1));
    echo_enc_free(&e);
}
int main(void){
    test("p=0.5",32768,1,100000);
    test("p=0.9 ones",58982,1,100000);
    test("p=0.9 zeros",58982,0,100000);
    test("p=0.99 ones",64881,1,100000);
    test("p=0.99 zeros",64881,0,100000);
    test("p=0.999 ones",65470,1,100000);
    test("p=0.01 ones",655,1,100000);
    test("p=0.01 zeros",655,0,100000);
    return 0;
}
