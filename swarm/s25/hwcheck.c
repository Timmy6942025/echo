#include <stdio.h>
int main(void){
#if defined(__ARM_FEATURE_CRC32)
  printf("__ARM_FEATURE_CRC32=1\n");
#else
  printf("__ARM_FEATURE_CRC32=0\n");
#endif
#if defined(__aarch64__)
  printf("aarch64\n");
#endif
  return 0;
}
