// wav.h  CW decoder test harness: read and write WAV files.
// MIT License.  Copyright (c) 2026 Bob Larkin.
//
// Writes 16-bit mono PCM.  Reads 8, 16, 24 or 32-bit PCM and 32-bit float,
// any number of channels (the first, left, channel is used), any rate.

#pragma once
#include <cstdio>
#include <cstdint>
#include <cstring>
#include <cmath>
#include <string>
#include <vector>

static inline bool wavWrite16(const std::string& path, int fs, const std::vector<float>& x) {
   FILE* f = fopen(path.c_str(), "wb");
   if(!f)  return false;
   uint32_t dataBytes = (uint32_t)(2*x.size());
   auto w32 = [&](uint32_t v) { fwrite(&v, 4, 1, f); };
   auto w16 = [&](uint16_t v) { fwrite(&v, 2, 1, f); };
   fwrite("RIFF", 1, 4, f);  w32(36 + dataBytes);  fwrite("WAVE", 1, 4, f);
   fwrite("fmt ", 1, 4, f);  w32(16);  w16(1);  w16(1);
   w32((uint32_t)fs);  w32((uint32_t)fs*2);  w16(2);  w16(16);
   fwrite("data", 1, 4, f);  w32(dataBytes);
   std::vector<int16_t> b(x.size());
   for(size_t i=0; i<x.size(); i++)
      {
      float v = x[i]*32767.0f;
      if(v > 32767.0f)  v = 32767.0f;
      if(v < -32767.0f) v = -32767.0f;
      b[i] = (int16_t)lrintf(v);
      }
   fwrite(b.data(), 2, b.size(), f);
   fclose(f);
   return true;
   }

static inline bool wavRead(const std::string& path, int& fs, std::vector<float>& x) {
   FILE* f = fopen(path.c_str(), "rb");
   if(!f)  return false;
   char id[4];  uint32_t sz;
   if(fread(id,1,4,f) != 4 || memcmp(id,"RIFF",4) || fread(&sz,4,1,f) != 1 ||
      fread(id,1,4,f) != 4 || memcmp(id,"WAVE",4))
      { fclose(f);  return false; }
   uint16_t fmt = 0, ch = 0, bits = 0;
   uint32_t rate = 0;
   bool ok = false;
   while(fread(id,1,4,f) == 4 && fread(&sz,4,1,f) == 1)
      {
      if(!memcmp(id,"fmt ",4))
         {
         std::vector<uint8_t> b(sz);
         if(fread(b.data(),1,sz,f) != sz)  break;
         memcpy(&fmt, &b[0], 2);   memcpy(&ch, &b[2], 2);
         memcpy(&rate, &b[4], 4);  memcpy(&bits, &b[14], 2);
         if(fmt == 0xFFFE && sz >= 26)  memcpy(&fmt, &b[24], 2);  // Extensible
         }
      else if(!memcmp(id,"data",4) && ch > 0)
         {
         std::vector<uint8_t> b(sz);
         size_t got = fread(b.data(),1,sz,f);
         int bps = bits/8, frame = bps*ch;
         size_t n = got/frame;
         x.resize(n);
         for(size_t i=0; i<n; i++)
            {
            const uint8_t* p = &b[i*frame];
            float v = 0.0f;
            if(fmt == 3 && bits == 32)       { memcpy(&v, p, 4); }
            else if(bits == 8)                 v = ((int)p[0] - 128)/128.0f;
            else if(bits == 16)              { int16_t s; memcpy(&s, p, 2);  v = s/32768.0f; }
            else if(bits == 24)              { int32_t s = (p[0]<<8)|(p[1]<<16)|(p[2]<<24);  v = s/2147483648.0f; }
            else if(bits == 32)              { int32_t s; memcpy(&s, p, 4);  v = s/2147483648.0f; }
            x[i] = v;
            }
         ok = true;
         break;
         }
      else
         fseek(f, sz + (sz & 1), SEEK_CUR);
      }
   fclose(f);
   fs = (int)rate;
   return ok;
   }
