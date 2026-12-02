/*
 * radioQ65Demodulator_F32.cpp
 *
 * Q65 receive front end.  See radioQ65Demodulator_F32.h.
 *
 * Copyright (c) 2026
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.  This program is distributed in
 * the hope that it will be useful, but WITHOUT ANY WARRANTY; without even
 * the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR
 * PURPOSE.  See the GNU General Public License for more details,
 * https://www.gnu.org/licenses/.
 */

#include "radioQ65Demodulator_F32.h"

// Decimation filters, Parks-McClellan designs, normalized to unity DC gain.
// Stage 0, 96 kHz to 48 kHz.  Pass 0-2900 Hz, stop above 45.1 kHz.
static const float32_t kQ65Dec0[15] = {
-1.247153203e-03f, 1.022180673e-04f, 1.209915609e-02f, -5.918034588e-04f, -6.006418339e-02f,
1.448349476e-03f, 2.992121800e-01f, 4.980824728e-01f, 2.992121800e-01f, 1.448349476e-03f,
-6.006418339e-02f, -5.918034588e-04f, 1.209915609e-02f, 1.022180673e-04f, -1.247153203e-03f };

// Stage 1, 48 kHz to 12 kHz.  Pass 0-2900 Hz (0.03 dB), stop above 9100 Hz (-76 dB).
static const float32_t kQ65Dec1[31] = {
-3.533316969e-04f, -6.560089709e-04f, -2.150948927e-04f, 1.837512830e-03f, 5.246196469e-03f,
7.604739078e-03f, 4.902544544e-03f, -5.610870925e-03f, -2.147297988e-02f, -3.301056618e-02f,
-2.615229580e-02f, 9.949193502e-03f, 7.440701355e-02f, 1.510583045e-01f, 2.136004282e-01f,
2.377304314e-01f, 2.136004282e-01f, 1.510583045e-01f, 7.440701355e-02f, 9.949193502e-03f,
-2.615229580e-02f, -3.301056618e-02f, -2.147297988e-02f, -5.610870925e-03f, 4.902544544e-03f,
7.604739078e-03f, 5.246196469e-03f, 1.837512830e-03f, -2.150948927e-04f, -6.560089709e-04f,
-3.533316969e-04f };

// Stage 2, 12 kHz to 6 kHz.  Pass 0-2800 Hz (0.02 dB), stop above 3200 Hz (-81 dB).
static const float32_t kQ65Dec2[123] = {
-1.082724780e-04f, -2.989299976e-04f, -1.475703262e-04f, 1.851330671e-04f, 1.743543088e-04f,
-2.408410666e-04f, -2.427459683e-04f, 3.044122277e-04f, 3.458504050e-04f, -3.798117083e-04f,
-4.777486690e-04f, 4.640710089e-04f, 6.430782930e-04f, -5.579604306e-04f, -8.457586160e-04f,
6.612659926e-04f, 1.091118400e-03f, -7.737727632e-04f, -1.384901854e-03f, 8.950230898e-04f,
1.733377465e-03f, -1.024514552e-03f, -2.143883394e-03f, 1.161240564e-03f, 2.624111563e-03f,
-1.304519153e-03f, -3.183531156e-03f, 1.453135464e-03f, 3.832790174e-03f, -1.605760528e-03f,
-4.584679436e-03f, 1.761140448e-03f, 5.455059857e-03f, -1.917622976e-03f, -6.463512788e-03f,
2.073597951e-03f, 7.635525175e-03f, -2.227274892e-03f, -9.004746530e-03f, 2.376951689e-03f,
1.061742868e-02f, -2.521052980e-03f, -1.253928530e-02f, 2.657723328e-03f, 1.486693914e-02f,
-2.785275251e-03f, -1.774884247e-02f, 2.901945609e-03f, 2.142524982e-02f, -3.006280243e-03f,
-2.631272397e-02f, 3.097560928e-03f, 3.320131963e-02f, -3.173416773e-03f, -4.378392146e-02f,
3.233767047e-03f, 6.247075685e-02f, -3.277425241e-03f, -1.054389452e-01f, 3.303844132e-03f,
3.183141097e-01f, 4.970872923e-01f, 3.183141097e-01f, 3.303844132e-03f, -1.054389452e-01f,
-3.277425241e-03f, 6.247075685e-02f, 3.233767047e-03f, -4.378392146e-02f, -3.173416773e-03f,
3.320131963e-02f, 3.097560928e-03f, -2.631272397e-02f, -3.006280243e-03f, 2.142524982e-02f,
2.901945609e-03f, -1.774884247e-02f, -2.785275251e-03f, 1.486693914e-02f, 2.657723328e-03f,
-1.253928530e-02f, -2.521052980e-03f, 1.061742868e-02f, 2.376951689e-03f, -9.004746530e-03f,
-2.227274892e-03f, 7.635525175e-03f, 2.073597951e-03f, -6.463512788e-03f, -1.917622976e-03f,
5.455059857e-03f, 1.761140448e-03f, -4.584679436e-03f, -1.605760528e-03f, 3.832790174e-03f,
1.453135464e-03f, -3.183531156e-03f, -1.304519153e-03f, 2.624111563e-03f, 1.161240564e-03f,
-2.143883394e-03f, -1.024514552e-03f, 1.733377465e-03f, 8.950230898e-04f, -1.384901854e-03f,
-7.737727632e-04f, 1.091118400e-03f, 6.612659926e-04f, -8.457586160e-04f, -5.579604306e-04f,
6.430782930e-04f, 4.640710089e-04f, -4.777486690e-04f, -3.798117083e-04f, 3.458504050e-04f,
3.044122277e-04f, -2.427459683e-04f, -2.408410666e-04f, 1.743543088e-04f, 1.851330671e-04f,
-1.475703262e-04f, -2.989299976e-04f, -1.082724780e-04f };

bool RadioQ65Demodulator_F32::setSampleRate_Hz(const float32_t &fs_Hz) {
   errorFlag = false;
   if(fs_Hz > 47900.0f && fs_Hz < 48100.0f)
      {
      sampleRateHz = 48000.0f;
      stage0Used = 0;
      }
   else if(fs_Hz > 95900.0f && fs_Hz < 96100.0f)
      {
      sampleRateHz = 96000.0f;
      stage0Used = 1;
      }
   else
      {
      errorFlag = true;   // update() will do nothing
      return false;
      }
   initStage(&st0, kQ65Dec0,  15, 2);
   initStage(&st1, kQ65Dec1,  31, 4);
   initStage(&st2, kQ65Dec2, 123, 2);
   return true;
   }

bool RadioQ65Demodulator_F32::begin(uint32_t _ringSize) {
   uint32_t n = 8192;
   while(n < _ringSize && n < 0x01000000UL)
      n <<= 1;
   if(ring.buf)
      {
      if(ring.size == n)
         return !errorFlag;
      int16_t *p = ring.buf;
      ring.buf = NULL;
      free(p);
      }
   int16_t *p = (int16_t*)malloc(n*sizeof(int16_t));
   if(p == NULL)
      return false;
   memset(p, 0, n*sizeof(int16_t));
   ring.size = n;
   ring.mask = n - 1;
   ring.count = 0;
   ring.scale = 16384.0f;
   ring.buf = p;          // Set last; update() checks this
   return !errorFlag;
   }

void RadioQ65Demodulator_F32::initStage(decStage *s, const float32_t *_h,
                                        uint16_t _n, uint16_t _M) {
   s->h = _h;
   s->nTaps = _n;
   s->M = _M;
   s->pos = 0;
   s->phase = 0;
   for(int i=0; i<2*Q65_DEC_STAGE_MAX_TAPS; i++)
      s->hist[i] = 0.0f;
   }

// Filters are symmetric, so the order of h[] does not matter.
bool RadioQ65Demodulator_F32::stagePush(decStage *s, float32_t x, float32_t *out) {
   s->hist[s->pos] = x;
   s->hist[s->pos + s->nTaps] = x;
   if(++s->pos >= s->nTaps)
      s->pos = 0;
   if(++s->phase < s->M)
      return false;
   s->phase = 0;
   // hist[pos ... pos+nTaps-1] is the delay line, oldest first
   const float32_t *d = &s->hist[s->pos];
   const float32_t *h = s->h;
   float32_t acc = 0.0f;
   for(int k=0; k<s->nTaps; k++)
      acc += h[k]*d[k];
   *out = acc;
   return true;
   }

void RadioQ65Demodulator_F32::writeRing(float32_t x) {
   float32_t a = fabsf(x);
   if(a > peak)
      peak = a;
   float32_t v = x*ring.scale;
   if(v > 32767.0f)        v = 32767.0f;
   else if(v < -32767.0f)  v = -32767.0f;
   uint32_t c = ring.count;
   ring.buf[c & ring.mask] = (int16_t)lrintf(v);
   ring.count = c + 1;     // Written after the data
   }

void RadioQ65Demodulator_F32::update(void) {
   audio_block_f32_t *blockIn;
   float32_t y0, y1, y2;

   blockIn = AudioStream_F32::receiveReadOnly_f32(0);
   if(!blockIn)
      return;
   if(errorFlag || !running || ring.buf == NULL)
      {
      AudioStream_F32::release(blockIn);
      return;
      }
   for(int k=0; k<blockIn->length; k++)
      {
      y0 = blockIn->data[k];
      if(stage0Used)
         {
         if(!stagePush(&st0, y0, &y0))
            continue;
         }
      if(!stagePush(&st1, y0, &y1))
         continue;
      if(!stagePush(&st2, y1, &y2))
         continue;
      writeRing(y2);
      }
   AudioStream_F32::release(blockIn);
   }
