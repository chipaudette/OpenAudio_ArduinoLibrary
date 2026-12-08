// Arduino.h  PC stand-in, for compiling library decoders in the test harness.
#pragma once
#include <cstdint>
#include <cstring>
#include <cstdio>
#include <cmath>
#ifndef PI
#define PI 3.14159265358979f
#endif
template<class T, class L, class H> static inline T constrain(T x, L lo, H hi)
   { return x < (T)lo ? (T)lo : (x > (T)hi ? (T)hi : x); }
#ifndef ARDUINO_STUB_NO_MINMAX
template<class T> static inline T max(T a, T b) { return a > b ? a : b; }
template<class T> static inline T min(T a, T b) { return a < b ? a : b; }
#endif
static inline void __disable_irq(void) {}
static inline void __enable_irq(void) {}
struct SerialStub {
   template<class T> void print(T)  {}
   template<class T> void print(T, int)  {}
   template<class T> void println(T)  {}
   template<class T> void println(T, int)  {}
   void println(void)  {}
   };
static SerialStub Serial;
