#include "echo.h"
#include <stdio.h>
int main(void){ printf("MATCH_BITS=%d SIZE=%u HIST=%u entry=%zu\n", ECHO_MATCH_BITS, ECHO_MATCH_SIZE, ECHO_HIST_MAX, sizeof(EchoEntry)); return 0; }
