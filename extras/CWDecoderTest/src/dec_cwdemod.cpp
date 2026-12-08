// dec_cwdemod.cpp  CW decoder test harness: wraps radioCWDemodulator_F32,
// the library class, as decoder "cwdemod".  MIT License.  (c) 2026 Bob Larkin.
#include <cstdio>
#include <cstdlib>
#include "decoder.h"
#include "radioCWDemodulator_F32.h"

class CWDemodDecoder : public Decoder {
public:
   CWDemodDecoder() : dec(AudioSettings_F32(12000.0f, 128)) {}
   const char* name(void) override { return "cwdemod"; }
   void begin(float fs, float pitch, float minWpm, float maxWpm) override {
      fs_ = fs;  dec.setSampleRate_Hz(fs);
      dec.setPitch(pitch, 100.0f);
      dec.setSpeedLimits(minWpm, maxWpm);
      // Options from the environment, for experiments
      if(getenv("CWD_LANG"))     dec.setLanguageWeight(atof(getenv("CWD_LANG")));
      if(getenv("CWD_LATENCY"))  dec.setLatency(atof(getenv("CWD_LATENCY")));
      if(getenv("CWD_SQUELCH"))  dec.setSquelch(atof(getenv("CWD_SQUELCH")));
      if(getenv("CWD_ACQ"))      dec.setAcquire(16, atof(getenv("CWD_ACQ")), 10.0f);
      if(getenv("CWD_MINSNR"))   dec.setMinSNR(atof(getenv("CWD_MINSNR")));
      if(getenv("CWD_GAP"))      dec.setNewStationGap(atof(getenv("CWD_GAP")));
      verbose = getenv("CWD_VERBOSE") != nullptr;
      }
   void block(const float* x) override {
      audio_block_f32_t b;
      for(int i=0; i<128; i++)  b.data[i] = x[i];
      dec.feed(&b);
      if(verbose && ++nb % (int)(dec_fs()/128.0f*5.0f) == 0)  report();
      }
   std::string take(void) override {
      std::string s;
      while(dec.available() > 0)  s += (char)dec.read();
      return s;
      }
   void report(void) override {
      cwStatus s;
      dec.getStatus(&s);
      static const char* st[] = {"search", "acquire", "track"};
      fprintf(stderr, "cwdemod: %s  pitch %.1f Hz  peak %.1f dB  SNR %.1f dB  %.1f WPM (eff %.1f)  "
              "wt %.2f  dash %.2f  esp %.2f/%.2f  csp %.2f  wsp %.2f  spread %.0f/%.0f%%  lc %u  acq %lu  prof %d\n",
              st[s.state], s.pitch_Hz, s.peak_dB, s.snr_dB, s.wpm, s.effWpm, s.weight, s.dashDot,
              s.elemSpaceDot, s.elemSpaceDash, s.charSpace, s.wordSpace, s.markSpread,
              s.spaceSpread, s.lcTicks, (unsigned long)s.acquisitions, s.profile);
      }
private:
   float dec_fs(void) { return fs_; }
   radioCWDemodulator_F32 dec;
   bool verbose = false;
   long nb = 0;
   float fs_ = 12000.0f;
   };

Decoder* makeCWDemod(void) { return new CWDemodDecoder; }
