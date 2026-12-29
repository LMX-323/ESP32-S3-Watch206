#include "../idf/main/steps.h"
#include "espruino/stepcount.c"
__declspec(dllexport) void reference_reset(void){
    stepcount_init();
    gate_open=false;
    active_sample_count=0;
}
__declspec(dllexport) int reference_step(int squared){
    return stepcount_new(squared);
}
