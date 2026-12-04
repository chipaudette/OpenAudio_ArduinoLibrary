/*
 * radioPUA43Demodulator_F32.cpp
 *
 * PUA43 receiver.  See radioPUA43Demodulator_F32.h.
 *
 * MIT License.  Copyright (c) 2026 Bob Larkin.  See radioPUA43Modulator_F32.h.
 * The decimation filters are the same designs as in RadioQ65Demodulator_F32.
 */

#include "radioPUA43Demodulator_F32.h"

// Decimation filters, Parks-McClellan designs, normalized to unity DC gain.
// Stage 0, 96 kHz to 48 kHz.  Pass 0-2900 Hz, stop above 45.1 kHz.
static const float32_t kPUA43Dec0[15] = {
-1.247153203e-03f, 1.022180673e-04f, 1.209915609e-02f, -5.918034588e-04f, -6.006418339e-02f,
1.448349476e-03f, 2.992121800e-01f, 4.980824728e-01f, 2.992121800e-01f, 1.448349476e-03f,
-6.006418339e-02f, -5.918034588e-04f, 1.209915609e-02f, 1.022180673e-04f, -1.247153203e-03f };

// Stage 1, 48 kHz to 12 kHz.  Pass 0-2900 Hz (0.03 dB), stop above 9100 Hz (-76 dB).
static const float32_t kPUA43Dec1[31] = {
-3.533316969e-04f, -6.560089709e-04f, -2.150948927e-04f, 1.837512830e-03f, 5.246196469e-03f,
7.604739078e-03f, 4.902544544e-03f, -5.610870925e-03f, -2.147297988e-02f, -3.301056618e-02f,
-2.615229580e-02f, 9.949193502e-03f, 7.440701355e-02f, 1.510583045e-01f, 2.136004282e-01f,
2.377304314e-01f, 2.136004282e-01f, 1.510583045e-01f, 7.440701355e-02f, 9.949193502e-03f,
-2.615229580e-02f, -3.301056618e-02f, -2.147297988e-02f, -5.610870925e-03f, 4.902544544e-03f,
7.604739078e-03f, 5.246196469e-03f, 1.837512830e-03f, -2.150948927e-04f, -6.560089709e-04f,
-3.533316969e-04f };

// Stage 2, 12 kHz to 6 kHz.  Pass 0-2800 Hz (0.02 dB), stop above 3200 Hz (-81 dB).
static const float32_t kPUA43Dec2[123] = {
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


// ----------------------------------------------------------------------
// Setup

bool RadioPUA43Demodulator_F32::setSampleRate_Hz(const float32_t &fs_Hz) {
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
      errorFlag = true;    // update() will do nothing
      return false;
      }
   initStage(&st0, kPUA43Dec0,  15, 2);
   initStage(&st1, kPUA43Dec1,  31, 4);
   initStage(&st2, kPUA43Dec2, 123, 2);
   return true;
   }

void RadioPUA43Demodulator_F32::initStage(decStage *s, const float32_t *_h,
                                          uint16_t _n, uint16_t _M) {
   s->h = _h;
   s->nTaps = _n;
   s->M = _M;
   s->pos = 0;
   s->phase = 0;
   for(int i=0; i<2*PUA43_DEC_MAX_TAPS; i++)
      s->hist[i] = 0.0f;
   }

// Filters are symmetric, so the order of h[] does not matter
bool RadioPUA43Demodulator_F32::stagePush(decStage *s, float32_t x, float32_t *out) {
   s->hist[s->pos] = x;
   s->hist[s->pos + s->nTaps] = x;
   if(++s->pos >= s->nTaps)
      s->pos = 0;
   if(++s->phase < s->M)
      return false;
   s->phase = 0;
   const float32_t *d = &s->hist[s->pos];
   const float32_t *h = s->h;
   float32_t acc = 0.0f;
   for(int k=0; k<s->nTaps; k++)
      acc += h[k]*d[k];
   *out = acc;
   return true;
   }

bool RadioPUA43Demodulator_F32::setSpacing(char _spacing) {
   if(_spacing >= 'a' && _spacing <= 'c')
      _spacing -= 32;
   if(_spacing < 'A' || _spacing > 'C')
      return false;
   spacing = (uint8_t)(_spacing - 'A');
   setupMode();
   return true;
   }

bool RadioPUA43Demodulator_F32::setSpacing(int _spacing) {
   if(_spacing >= 'A')
      return setSpacing((char)_spacing);
   if(_spacing < 0 || _spacing > 2)
      return false;
   return setSpacing((char)('A' + _spacing));
   }

bool RadioPUA43Demodulator_F32::setLength(uint8_t _length) {
   if(_length != 14 && _length != 28)
      return false;
   length = _length;
   setupMode();
   return true;
   }

void RadioPUA43Demodulator_F32::setBaseFrequency(float32_t _f0) {
   if(_f0 <= 0.0f)
      return;
   baseHz = _f0;
   setupMode();
   }

void RadioPUA43Demodulator_F32::setTuningFrequency(float32_t _f) {
   if(_f <= 0.0f)
      return;
   tuneHz = _f;
   setupMode();
   }

void RadioPUA43Demodulator_F32::getModeName(char* _s) {
   sprintf(_s, "PUA43-%c%d", (char)('A' + spacing), length);
   }

// Window, frequencies and rotor steps for the mode.  Clears everything.
// Receiving stops first.  update() then only decimates, and does not use
// anything changed here, so interrupts can stay on.  That matters on a
// Teensy 3.x, where the double precision cos() is done in software.
void RadioPUA43Demodulator_F32::setupMode(void) {
   startPending = false;
   state = PUA43_RX_IDLE;
   float32_t df = pua43ToneSpacing_Hz(spacing);
   binHz = 0.25f*df;                                 // As the DSP-10
   winN = (uint16_t)(0.5f + PUA43_FS_DEC/binHz);     // 2560, 1280, 640
   if(winN > PUA43_WIN_MAX)
      winN = PUA43_WIN_MAX;
   hop = winN/2;
   winPower = 0.0f;
   for(int n=0; n<winN; n++)
      {
      window[n] = 0.5f - 0.5f*cosf(2.0f*PI*(float32_t)n/(float32_t)winN);
      winPower += window[n]*window[n];
      }
   // Message frequencies: 43 tones, then 44 noise points between them
   for(int k=0; k<PUA43_NMSGF; k++)
      {
      double f;
      if(k < PUA43_NTONE)
         f = baseHz + df*k;
      else
         f = baseHz + df*((k - PUA43_NTONE) - 0.5);
      double w = 2.0*M_PI*f/(double)PUA43_FS_DEC;
      cMsg[k] = (float32_t)cos(w);
      sMsg[k] = (float32_t)sin(w);
      }
   // Tuning trace, +/-40 points of half a bin around tuneHz
   for(int k=0; k<PUA43_TUNE_POINTS; k++)
      {
      double f = tuneHz + 0.5*binHz*(k - PUA43_TUNE_POINTS/2);
      double w = 2.0*M_PI*f/(double)PUA43_FS_DEC;
      cTune[k] = (float32_t)cos(w);
      sTune[k] = (float32_t)sin(w);
      }
   for(int i=0; i<PUA43_NTONE; i++)
      noiseAvg[i] = 0.0f;
   noiseCount = 0;
   for(int p=0; p<PUA43_MAX_LENGTH; p++)
      {
      pileCount[p] = 0;
      for(int s=0; s<PUA43_NUM_SYMBOLS; s++)
         pile[p][s] = 0.0f;
      }
   minutes = 0;
   for(int k=0; k<PUA43_TUNE_POINTS; k++)
      tuneSum[k] = 0.0f;
   tuneCount = 0;
   lastSlot = -1;
   newData = false;
   }

void RadioPUA43Demodulator_F32::clearIntegration(void) {
   __disable_irq();
   for(int p=0; p<PUA43_MAX_LENGTH; p++)
      {
      pileCount[p] = 0;
      for(int s=0; s<PUA43_NUM_SYMBOLS; s++)
         pile[p][s] = 0.0f;
      }
   minutes = 0;
   __enable_irq();
   }

void RadioPUA43Demodulator_F32::clearTuning(void) {
   __disable_irq();
   for(int k=0; k<PUA43_TUNE_POINTS; k++)
      tuneSum[k] = 0.0f;
   tuneCount = 0;
   __enable_irq();
   }

bool RadioPUA43Demodulator_F32::startMinute(uint16_t _minuteOfDay) {
   if(_minuteOfDay >= PUA43_STIR_SIZE)
      return false;
   __disable_irq();
   pendingMinute = _minuteOfDay;
   startPending = true;            // Started by update(), at a block boundary
   __enable_irq();
   return true;
   }

// ----------------------------------------------------------------------
// Measurement, called from update()

// Set up the frequencies and windows for slot (0-27) or the tuning period (28)
void RadioPUA43Demodulator_F32::beginSlot(void) {
   slotSample = 0;
   t0 = 90;                                  // 15 ms, after the key-up gap and ramp
   if(slot < PUA43_MSG_SLOTS)
      {
      nF = PUA43_NMSGF;
      cStep = cMsg;   sStep = sMsg;
      slotLen = 12000;                       // 2 s
      t1 = 11700;                            // 1.95 s
      }
   else
      {
      nF = PUA43_TUNE_POINTS;
      cStep = cTune;  sStep = sTune;
      slotLen = 21900;                       // 56 to 59.65 s
      t1 = 21900;
      }
   for(int k=0; k<nF; k++)
      {
      rotC[k] = 1.0f;
      rotS[k] = 0.0f;
      slotPow[k] = 0.0f;
      }
   nWin = 0;
   bank[0].start = t0;
   bank[1].start = t0 + hop;
   bank[0].active = bank[1].active = false;
   }

// One 6 kHz sample
void RadioPUA43Demodulator_F32::sample6k(float32_t x) {
   // Start a window in either bank?
   for(int b=0; b<2; b++)
      {
      winBank *pb = &bank[b];
      if(!pb->active && slotSample == pb->start && pb->start + winN <= t1)
         {
         pb->active = true;
         pb->n = 0;
         for(int k=0; k<nF; k++)
            pb->re[k] = pb->im[k] = 0.0f;
         }
      }
   // Accumulate x*w*exp(-jwn).  The rotors run on slot time, shared by the
   // two banks; the phase reference does not change the power.
   bool a0 = bank[0].active,  a1 = bank[1].active;
   if(a0 || a1)
      {
      float32_t xw0 = a0 ? x*window[bank[0].n] : 0.0f;
      float32_t xw1 = a1 ? x*window[bank[1].n] : 0.0f;
      float32_t *re0 = bank[0].re, *im0 = bank[0].im;
      float32_t *re1 = bank[1].re, *im1 = bank[1].im;
      for(int k=0; k<nF; k++)
         {
         float32_t c = rotC[k],  s = rotS[k];
         re0[k] += xw0*c;   im0[k] += xw0*s;
         re1[k] += xw1*c;   im1[k] += xw1*s;
         rotC[k] = c*cStep[k] - s*sStep[k];       // Advance one sample
         rotS[k] = s*cStep[k] + c*sStep[k];
         }
      }
   else
      {
      for(int k=0; k<nF; k++)
         {
         float32_t c = rotC[k],  s = rotS[k];
         rotC[k] = c*cStep[k] - s*sStep[k];
         rotS[k] = s*cStep[k] + c*sStep[k];
         }
      }
   // Keep the rotors at unit length
   if((slotSample & 0xFF) == 0xFF)
      {
      for(int k=0; k<nF; k++)
         {
         float32_t g = 1.5f - 0.5f*(rotC[k]*rotC[k] + rotS[k]*rotS[k]);
         rotC[k] *= g;
         rotS[k] *= g;
         }
      }
   // Finish windows
   for(int b=0; b<2; b++)
      {
      winBank *pb = &bank[b];
      if(pb->active && ++pb->n >= winN)
         {
         for(int k=0; k<nF; k++)
            slotPow[k] += pb->re[k]*pb->re[k] + pb->im[k]*pb->im[k];
         nWin++;
         pb->active = false;
         pb->start += winN;               // The other bank fills in between
         }
      }
   if(++slotSample >= slotLen)
      endSlot();
   }

void RadioPUA43Demodulator_F32::endSlot(void) {
   if(nWin > 0)
      {
      if(slot < PUA43_MSG_SLOTS)
         endMsgSlot();
      else
         endTunePeriod();
      lastSlot = (int8_t)slot;
      newData = true;
      }
   if(slot >= PUA43_MSG_SLOTS)          // Tuning period done, end of minute
      {
      state = PUA43_RX_IDLE;
      return;
      }
   if(++slot >= PUA43_MSG_SLOTS)
      state = PUA43_RX_TUNE;
   beginSlot();
   }

void RadioPUA43Demodulator_F32::endMsgSlot(void) {
   float32_t inv = 1.0f/(float32_t)nWin;
   // Noise at each tone: the two neighbors, averaged over many slots
   float32_t meanN = 0.0f;
   for(int i=0; i<PUA43_NTONE; i++)
      {
      float32_t nNow = 0.5f*inv*(slotPow[PUA43_NTONE + i] + slotPow[PUA43_NTONE + i + 1]);
      if(noiseCount < noiseN)
         noiseAvg[i] += (nNow - noiseAvg[i])/(float32_t)(noiseCount + 1);
      else
         noiseAvg[i] += (nNow - noiseAvg[i])/(float32_t)noiseN;
      meanN += noiseAvg[i];
      }
   noiseCount++;
   meanN /= (float32_t)PUA43_NTONE;
   if(meanN <= 0.0f)
      return;                           // No input at all
   // Position, and add the 43 normalized powers into its pile, with the
   // stir removed.  Until the per-tone noise has settled, use the mean.
   uint8_t p = (length == 14) ? (slot % 14) : slot;
   for(int k=0; k<PUA43_NTONE; k++)
      {
      float32_t nk = (noiseCount >= 20 && noiseAvg[k] > 0.0f) ? noiseAvg[k] : meanN;
      pile[p][pua43Symbol((uint8_t)k, stirR)] += inv*slotPow[k]/nk;
      }
   pileCount[p]++;
   }

void RadioPUA43Demodulator_F32::endTunePeriod(void) {
   float32_t inv = 1.0f/(float32_t)nWin;
   float32_t meanN = 0.0f;
   for(int i=0; i<PUA43_NTONE; i++)
      meanN += noiseAvg[i];
   meanN /= (float32_t)PUA43_NTONE;
   if(meanN <= 0.0f)
      meanN = 1.0f;
   for(int k=0; k<PUA43_TUNE_POINTS; k++)
      tuneSum[k] += inv*slotPow[k]/meanN;
   tuneCount++;
   }

void RadioPUA43Demodulator_F32::update(void) {
   audio_block_f32_t *blockIn;
   float32_t y0, y1, y2;

   blockIn = AudioStream_F32::receiveReadOnly_f32(0);
   if(!blockIn)
      return;
   if(errorFlag)
      {
      AudioStream_F32::release(blockIn);
      return;
      }
   if(startPending)                     // startMinute() was called
      {
      startPending = false;
      stirR = pua43Stir[pendingMinute];
      slot = 0;
      beginSlot();
      state = PUA43_RX_MSG;
      minutes++;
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
      float32_t a = fabsf(y2);
      if(a > peak)
         peak = a;
      if(state != PUA43_RX_IDLE)
         sample6k(y2);
      }
   AudioStream_F32::release(blockIn);
   }

// ----------------------------------------------------------------------
// Results, called from loop()

void RadioPUA43Demodulator_F32::getResults(pua43Result* r) {
   static float32_t pl[PUA43_MAX_LENGTH][PUA43_NUM_SYMBOLS];
   static uint32_t  cnt[PUA43_MAX_LENGTH];
   static float32_t ts[PUA43_TUNE_POINTS];
   static float32_t nAvgCopy[PUA43_NTONE];
   uint32_t tc;

   __disable_irq();                     // A consistent copy
   memcpy(pl, pile, sizeof(pl));
   memcpy(cnt, pileCount, sizeof(cnt));
   memcpy(ts, tuneSum, sizeof(ts));
   memcpy(nAvgCopy, noiseAvg, sizeof(nAvgCopy));
   tc = tuneCount;
   r->nMinutes = minutes;
   r->stir = stirR;
   r->slot = lastSlot;
   __enable_irq();

   r->length = length;
   r->spacing = (char)('A' + spacing);
   // Noise bandwidth of a Hann bin, for the SNR estimate
   float32_t enbw = 1.5f*binHz;
   uint32_t nMin = 0xFFFFFFFF;
   for(int p=0; p<length; p++)
      {
      float32_t *v = pl[p];
      int i1 = 0;
      for(int s=1; s<PUA43_NUM_SYMBOLS; s++)
         if(v[s] > v[i1])  i1 = s;
      int i2 = (i1 == 0) ? 1 : 0;
      for(int s=0; s<PUA43_NUM_SYMBOLS; s++)
         if(s != i1 && v[s] > v[i2])  i2 = s;
      // Mean of all 43 for the DSP-10 ratio.  The mean and standard
      // deviation of the 41 others, without the best two, for the
      // confidence, so that a strong character does not hide itself.
      float32_t sum = 0.0f, sumO = 0.0f, sumSqO = 0.0f;
      for(int s=0; s<PUA43_NUM_SYMBOLS; s++)
         {
         sum += v[s];
         if(s != i1 && s != i2)
            {
            sumO += v[s];
            sumSqO += v[s]*v[s];
            }
         }
      float32_t mean = sum/(float32_t)PUA43_NUM_SYMBOLS;
      float32_t meanO = sumO/(float32_t)(PUA43_NUM_SYMBOLS - 2);
      float32_t var = sumSqO/(float32_t)(PUA43_NUM_SYMBOLS - 2) - meanO*meanO;
      float32_t sigma = (var > 0.0f) ? sqrtf(var) : 0.0f;
      r->count[p] = cnt[p];
      if(cnt[p] < nMin)  nMin = cnt[p];
      if(cnt[p] == 0 || sigma <= 0.0f)
         {
         r->best[p] = r->second[p] = ' ';
         r->level[p] = r->level2[p] = 0;
         r->z[p] = r->z2[p] = 0.0f;
         r->ratio_dB[p] = 0.0f;
         r->snr2500[p] = -99.0f;
         continue;
         }
      r->best[p] = pua43SymbolToChar((uint8_t)i1);
      r->second[p] = pua43SymbolToChar((uint8_t)i2);
      r->z[p] = (v[i1] - meanO)/sigma;
      r->z2[p] = (v[i2] - meanO)/sigma;
      r->level[p]  = (r->z[p]  < conf1) ? 0 : ((r->z[p]  < conf2) ? 1 : 2);
      r->level2[p] = (r->z2[p] < conf1) ? 0 : ((r->z2[p] < conf2) ? 1 : 2);
      r->ratio_dB[p] = (mean > 0.0f) ? 10.0f*log10f(v[i1]/mean) : 0.0f;
      // Each pile value is about 1.0 per slot for noise alone, so the
      // excess is the signal to noise ratio in one bin.
      float32_t snrBin = v[i1]/(float32_t)cnt[p] - 1.0f;
      r->snr2500[p] = (snrBin > 0.0f) ? 10.0f*log10f(snrBin*enbw/2500.0f) : -99.0f;
      }
   for(int p=length; p<PUA43_MAX_LENGTH; p++)
      {
      r->best[p] = r->second[p] = 0;
      r->level[p] = r->level2[p] = 0;
      r->z[p] = r->z2[p] = r->ratio_dB[p] = 0.0f;
      r->snr2500[p] = -99.0f;
      r->count[p] = 0;
      }
   r->best[length] = r->second[length] = 0;
   r->best[PUA43_MAX_LENGTH] = r->second[PUA43_MAX_LENGTH] = 0;
   // A 14 character message is received twice a minute
   r->nMessages = (nMin == 0xFFFFFFFF) ? 0 : nMin;
   r->integrationGain_dB = (r->nMessages > 0) ? 5.0f*log10f((float32_t)r->nMessages) : 0.0f;

   // Spread of the noise over the 43 tones
   float32_t s1 = 0.0f, s2 = 0.0f;
   for(int i=0; i<PUA43_NTONE; i++)
      {
      s1 += nAvgCopy[i];
      s2 += nAvgCopy[i]*nAvgCopy[i];
      }
   s1 /= (float32_t)PUA43_NTONE;
   s2 = s2/(float32_t)PUA43_NTONE - s1*s1;
   r->noiseSigmaRatio = (s1 > 0.0f && s2 > 0.0f) ? sqrtf(s2)/s1 : 0.0f;

   // Tuning trace
   r->tuneCount = tc;
   r->tuneCenter_Hz = tuneHz;
   r->tuneStep_Hz = 0.5f*binHz;
   r->tunePeak_dB = 0.0f;
   r->freqError_Hz = 0.0f;
   float32_t tm = 0.0f;
   for(int k=0; k<PUA43_TUNE_POINTS; k++)
      tm += ts[k];
   tm /= (float32_t)PUA43_TUNE_POINTS;
   if(tc == 0 || tm <= 0.0f)
      {
      for(int k=0; k<PUA43_TUNE_POINTS; k++)
         r->tune_dB[k] = 0.0f;
      return;
      }
   int im = 1;
   for(int k=0; k<PUA43_TUNE_POINTS; k++)
      {
      r->tune_dB[k] = 10.0f*log10f((ts[k] > 0.0f ? ts[k] : 1.0e-20f)/tm);
      if(k > 0 && k < PUA43_TUNE_POINTS-1 && r->tune_dB[k] > r->tune_dB[im])
         im = k;
      }
   r->tunePeak_dB = r->tune_dB[im];
   float32_t yl = r->tune_dB[im-1], yc = r->tune_dB[im], yh = r->tune_dB[im+1];
   float32_t den = yl - 2.0f*yc + yh;
   float32_t d = (den < 0.0f) ? 0.5f*(yl - yh)/den : 0.0f;
   r->freqError_Hz = r->tuneStep_Hz*((float32_t)(im - PUA43_TUNE_POINTS/2) + d);
   }

void RadioPUA43Demodulator_F32::printInfo(void) {
   char name[12];
   getModeName(name);
   Serial.print("PUA43 receive ");
   Serial.println(state == PUA43_RX_IDLE ? "idle" : (state == PUA43_RX_MSG ? "measuring message" : "measuring tuning"));
   Serial.print("Mode                 = "); Serial.println(name);
   Serial.print("Sample rate, Hz      = "); Serial.println(sampleRateHz);
   if(errorFlag)
      Serial.println("ERROR: sample rate must be 48000 or 96000");
   Serial.print("Base F0, Hz          = "); Serial.println(baseHz, 3);
   Serial.print("Tone spacing, Hz     = "); Serial.println(pua43ToneSpacing_Hz(spacing), 3);
   Serial.print("Bin width, Hz        = "); Serial.println(binHz, 4);
   Serial.print("Window, samples      = "); Serial.println(winN);
   Serial.print("Tuning tone, Hz      = "); Serial.println(tuneHz, 1);
   Serial.print("Stir R               = "); Serial.println(stirR);
   Serial.print("Slot                 = "); Serial.println(getSlotNumber());
   Serial.print("Minutes received     = "); Serial.println(minutes);
   Serial.print("Noise slots averaged = "); Serial.println(noiseCount);
   Serial.print("Tuning periods       = "); Serial.println(tuneCount);
   }
