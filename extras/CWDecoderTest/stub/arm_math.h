// arm_math.h  PC stand-in for the CMSIS DSP functions the decoders use.
#pragma once
#include <cmath>
typedef float float32_t;
static inline float32_t arm_cos_f32(float32_t x) { return cosf(x); }
static inline float32_t arm_sin_f32(float32_t x) { return sinf(x); }
