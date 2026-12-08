// decoders.cpp  CW decoder test harness: the list of decoders under test.
// To add one, wrap it in a Decoder (see dec_baseline.cpp) and add it here.
#include <cstdio>
#include "decoder.h"

Decoder* makeBaseline(void);
Decoder* makeCWDemod(void);

struct Entry { const char* name; Decoder* (*make)(void); const char* about; };
static const Entry table[] = {
   {"baseline", makeBaseline, "AudioAnalyzeMorse_F32 experiment, with a Q 3.5 bandpass"},
   {"cwdemod",  makeCWDemod,  "radioCWDemodulator_F32, the library class"},
   };

Decoder* makeDecoder(const std::string& name) {
   for(auto& e : table)  if(name == e.name)  return e.make();
   return nullptr;
   }

void listDecoders(void) {
   for(auto& e : table)  fprintf(stderr, "  %-12s %s\n", e.name, e.about);
   }
