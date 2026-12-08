// cwdecode.cpp  CW decoder test harness: run a decoder on a WAV file.
// MIT License.  Copyright (c) 2026 Bob Larkin.
//
//   cwdecode [-d baseline] [-pitch 600] [-min 5] [-max 60] [-t] in.wav > out.txt
//
// The WAV file is fed to the decoder in 128-sample blocks, as on the
// Teensy, followed by 3 s of silence so the last characters come out.
// The decoded text goes to stdout.  -t also prints, to stderr, the time
// (s into the file) at which each piece of text came out, to see latency.
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>
#include "wav.h"
#include "decoder.h"

int main(int argc, char** argv) {
   std::string dname = "baseline", file;
   float pitch = 600.0f, minW = 5.0f, maxW = 60.0f;
   bool times = false;
   for(int i=1; i<argc; i++)
      {
      std::string a = argv[i];
      if(a == "-d" && i + 1 < argc)          dname = argv[++i];
      else if(a == "-pitch" && i + 1 < argc) pitch = atof(argv[++i]);
      else if(a == "-min" && i + 1 < argc)   minW = atof(argv[++i]);
      else if(a == "-max" && i + 1 < argc)   maxW = atof(argv[++i]);
      else if(a == "-t")                     times = true;
      else if(a[0] != '-')                   file = a;
      else  { file.clear();  break; }
      }
   Decoder* d = makeDecoder(dname);
   if(file.empty() || !d)
      {
      fprintf(stderr, "cwdecode [-d name] [-pitch Hz] [-min wpm] [-max wpm] [-t] in.wav\nDecoders:\n");
      listDecoders();
      return 1;
      }
   int fs;
   std::vector<float> x;
   if(!wavRead(file, fs, x))  { fprintf(stderr, "cwdecode: can't read %s\n", file.c_str());  return 1; }
   x.resize(x.size() + 3*fs, 0.0f);
   x.resize((x.size() + 127)/128*128, 0.0f);
   d->begin((float)fs, pitch, minW, maxW);
   std::string all;
   for(size_t i=0; i<x.size(); i+=128)
      {
      d->block(&x[i]);
      std::string s = d->take();
      if(!s.empty())
         {
         all += s;
         if(times)  fprintf(stderr, "%8.3f %s\n", (double)(i + 128)/fs, s.c_str());
         }
      }
   printf("%s\n", all.c_str());
   d->report();
   delete d;
   return 0;
   }
