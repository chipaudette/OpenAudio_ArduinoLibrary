// decoder.h  CW decoder test harness: the interface every decoder under test
// is wrapped in.  MIT License.  Copyright (c) 2026 Bob Larkin.
#pragma once
#include <string>

class Decoder {
public:
   virtual ~Decoder() {}
   virtual const char* name(void) = 0;
   // Called once.  pitch is the expected tone, Hz.
   virtual void begin(float fs, float pitch, float minWpm, float maxWpm) = 0;
   // 128 samples, as one Teensy audio block
   virtual void block(const float* x) = 0;
   // Text decoded since the last call
   virtual std::string take(void) = 0;
   // Optional end-of-file report (speed, ratios, ...), to stderr
   virtual void report(void) {}
   };

// Make a decoder by name; nullptr if there is none.  decoders.cpp
Decoder* makeDecoder(const std::string& name);
void listDecoders(void);
