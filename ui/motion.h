#pragma once
#include <stdint.h>

// Finite ease-out with continuous position, velocity and acceleration at
// rest. For t in [0, 1] and u = 1-t:
//   x = end - (end-start) * u^3 * (1+3t) + tangent * t * u^3
// The tangent is the release velocity times the flight time, in pixels
// (or units of the animated property). A tangent in [0, 3*distance]
// is monotone. Unlike frame-based integration, a missed tick never adds lag.
// Q12 time, Q15 basis. The UI's ranges (0..1000, coordinates, and velocity
// tangents) fit 32-bit products, including rounding in either direction.
static inline int32_t motion_sample(int32_t start,int32_t end,int32_t elapsed,
                                    int32_t duration,int32_t tangent){
    if(elapsed<=0)return start;
    if(elapsed>=duration)return end;
    int32_t t=(elapsed*4096+duration/2)/duration,u=4096-t;
    int32_t square=(u*u+256)>>9;
    int32_t cube=(square*u+2048)>>12;
    int32_t coast=(cube*t+2048)>>12;
    int32_t ease=32768-cube-3*coast;
    int32_t delta=(end-start)*ease+tangent*coast;
    return start+(delta+(delta<0?-16384:16384))/32768;
}
