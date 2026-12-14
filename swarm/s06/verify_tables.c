#include "fastlz.c"
#include <stdio.h>
int main(void){
    for (uint32_t l=0; l<=524288; l++) {
        int ref=NLL-1;
        for(int i=0;i<NLL;i++) if(l<LL_BASE[i+1]){ref=i;break;}
        if(ll_code(l)!=ref){printf("LL bad %u: %d != %d\n",l,ll_code(l),ref);return 1;}
    }
    for (uint32_t l=0; l<=65535; l++) {
        int ref=NML-1;
        for(int i=1;i<NML;i++) if(l<ML_BASE[i+1]){ref=i;break;}
        if(ml_code(l)!=ref){printf("ML bad %u: %d != %d\n",l,ml_code(l),ref);return 1;}
    }
    puts("tables OK");
    return 0;
}
