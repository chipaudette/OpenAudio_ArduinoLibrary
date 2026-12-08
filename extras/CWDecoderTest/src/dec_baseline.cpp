// dec_baseline.cpp  CW decoder test harness: wraps AudioAnalyzeMorse_F32,
// the experimental decoder in the library root, as the "baseline".
// A bandpass biquad (Q 3.5) goes in front of it, as in its example
// CWSendReceive13WPM.ino.  MIT License.  Copyright (c) 2026 Bob Larkin.
#include <cmath>
#include "decoder.h"
#include "AudioAnalyzeMorse_F32.h"

class BaselineDecoder : public Decoder {
public:
   const char* name(void) override { return "baseline"; }
   void begin(float fs, float pitch, float minWpm, float maxWpm) override {
      // RBJ bandpass, 0 dB peak gain
      double w0 = 2.0*M_PI*pitch/fs, al = sin(w0)/(2.0*3.5), a0 = 1.0 + al;
      b0 = al/a0;  b2 = -al/a0;  a1 = -2.0*cos(w0)/a0;  a2 = (1.0 - al)/a0;
      dec.configure(pitch, fs, 65.0f);
      dec.setMaxWPM(maxWpm);
      dec.setMinWPM(minWpm);
      dec.reset();
      }
   void block(const float* x) override {
      audio_block_f32_t b;
      for(int i=0; i<128; i++)
         {
         double y = b0*x[i] + z1;
         z1 = -a1*y + z2;            // b1 = 0
         z2 = b2*x[i] - a2*y;
         b.data[i] = (float)y;
         }
      dec.feed(&b);
      }
   std::string take(void) override {
      std::string s;
      while(dec.available() > 0)  s += (char)dec.read();
      return s;
      }
   void report(void) override {
      fprintf(stderr, "baseline: speed estimate %.1f WPM\n", dec.getEstimatedWPM());
      }
private:
   AudioAnalyzeMorse_F32 dec;
   double b0 = 0, b2 = 0, a1 = 0, a2 = 0, z1 = 0, z2 = 0;
   };

Decoder* makeBaseline(void) { return new BaselineDecoder; }
