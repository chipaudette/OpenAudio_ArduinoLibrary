/*
 * radioQ65ModulatorFading_F32.cpp
 *
 * TEST ONLY. See radioQ65ModulatorFading_F32.h
 * License: MIT License. Use at your own risk.
 */

#include "radioQ65ModulatorFading_F32.h"
#include "sinTable512_f32.h"

bool RadioQ65ModulatorFading_F32::sendData(const char* _data, int16_t _specialCase) {
   // Prepare the fading before the base class starts the transmission,
   // so update() never sees a half-initialized state.
   if(!q65Transmit && _specialCase != 1)
      resetFading();
   return RadioQ65Modulator_F32::sendData(_data, _specialCase);
   }

// Design the FIR filter whose response is sqrt(Doppler power spectrum),
// by numerically evaluating the inverse Fourier transform at the tap times.
void RadioQ65ModulatorFading_F32::designFadingFilter(void) {
   const int nc = (Q65_FADE_NTAPS - 1)/2;      // Center tap
   float32_t fsBlock = sampleRateHz/(float32_t)blockLen;

   decim = 1;
   if(spread > 0.0f)
      {
      decim = (uint32_t)(fsBlock/(16.0f*spread));
      if(decim < 1) decim = 1;
      }
   fsFade = fsBlock/(float32_t)decim;
   segLen = decim*blockLen;
   invSegLen = 1.0f/(float32_t)segLen;

   if(spread <= 0.0f)        // No fading
      {
      for(int n=0; n<Q65_FADE_NTAPS; n++)  hFade[n] = 0.0f;
      hFade[nc] = 1.0f;
      return;
      }

   // Amplitude response A(f) from 0 to fsFade/2, 512 points
   const int nf = 512;
   float32_t df = 0.5f*fsFade/(float32_t)nf;
   float32_t sigma = spread/2.35482f;  // Gaussian: FWHM = 2.35482*sigma
   for(int n=0; n<Q65_FADE_NTAPS; n++)
      hFade[n] = 0.0f;
   for(int k=0; k<nf; k++)
      {
      float32_t f = df*(float32_t)k;
      float32_t a = 0.0f;
      if(shape == Q65_SPREAD_GAUSS)
         {
         float32_t r = f/sigma;
         if(r < 10.0f)  a = expf(-0.25f*r*r);  // sqrt of exp(-r^2/2)
         }
      else       // WSJT-X q65sim truncated Lorentzian, b=6, cutoff x=3
         {
         float32_t x = 6.0f*f/spread;
         if(x < 3.0f)  a = sqrtf(1.111f/(1.0f + x*x) - 0.1f);
         }
      if(a == 0.0f) continue;
      float32_t w = (k == 0) ? 1.0f : 2.0f;   // Both +f and -f
      float32_t dw = 2.0f*PI*f/fsFade;
      for(int n=0; n<Q65_FADE_NTAPS; n++)
         hFade[n] += w*a*cosf(dw*(float32_t)(n - nc));
      }

   // Hann window and normalize to unit power gain
   float32_t sumSq = 0.0f;
   for(int n=0; n<Q65_FADE_NTAPS; n++)
      {
      hFade[n] *= 0.5f*(1.0f - cosf(2.0f*PI*(float32_t)(n + 1)/(float32_t)(Q65_FADE_NTAPS + 1)));
      sumSq += hFade[n]*hFade[n];
      }
   float32_t g = 1.0f/sqrtf(sumSq);
   for(int n=0; n<Q65_FADE_NTAPS; n++)
      hFade[n] *= g;
   }

// Fill the delay line with new noise so the first output is already
// in the steady state, then get the first two fading samples.
void RadioQ65ModulatorFading_F32::resetFading(void) {
   for(int n=0; n<Q65_FADE_NTAPS; n++)
      gaussPair(&dlI[n], &dlQ[n]);
   dlIndex = 0;
   nextFadingSample(&gPrevI, &gPrevQ);
   nextFadingSample(&gNextI, &gNextQ);
   segPos = 0;
   fadePower = gPrevI*gPrevI + gPrevQ*gPrevQ;
   }

void RadioQ65ModulatorFading_F32::nextFadingSample(float32_t* gI, float32_t* gQ) {
   if(spread <= 0.0f)
      {
      *gI = 1.0f;  *gQ = 0.0f;
      return;
      }
   // New input sample replaces the oldest
   gaussPair(&dlI[dlIndex], &dlQ[dlIndex]);
   if(++dlIndex >= Q65_FADE_NTAPS)  dlIndex = 0;
   // FIR, dlIndex is now the oldest sample. Taps are symmetric, so the
   // order does not matter.
   float32_t sI = 0.0f, sQ = 0.0f;
   uint16_t j = dlIndex;
   for(int n=0; n<Q65_FADE_NTAPS; n++)
      {
      sI += hFade[n]*dlI[j];
      sQ += hFade[n]*dlQ[j];
      if(++j >= Q65_FADE_NTAPS)  j = 0;
      }
   // Rician: steady component plus scattered component, total power 1
   *gI = kSteady + kScatter*sI;
   *gQ = kScatter*sQ;
   }

// xorshift32, returns (0, 1]
float32_t RadioQ65ModulatorFading_F32::uniformRand(void) {
   rngState ^= rngState << 13;
   rngState ^= rngState >> 17;
   rngState ^= rngState << 5;
   return ((float32_t)(rngState >> 8) + 1.0f)*(1.0f/16777216.0f);
   }

// Box-Muller, two independent Gaussians each with variance 1/2, so
// x + jy is complex Gaussian with E{|x+jy|^2} = 1
void RadioQ65ModulatorFading_F32::gaussPair(float32_t* x, float32_t* y) {
   float32_t r = sqrtf(-logf(uniformRand()));
   float32_t t = 2.0f*PI*uniformRand();
   *x = r*cosf(t);
   *y = r*sinf(t);
   }

void RadioQ65ModulatorFading_F32::update(void) {
   audio_block_f32_t *blockOut;
   uint16_t index, indexC;
   float32_t s, c, gI, gQ, mag, frac, fDoppler;

   if(!q65Transmit)
      return;
   blockOut = AudioStream_F32::allocate_f32();
   if (!blockOut)
      return;

   float32_t toneSpacing = getToneSpacing_Hz();
   int nBlock = blockOut->length;
   for(int kk=0; kk<nBlock; kk++)
      {
      if(!q65Transmit)
         {
         blockOut->data[kk] = 0.0f;
         continue;
         }
      if(sampleSent >= nextSymbolStart)    // Start of a new symbol
         {
         symbolCount++;
         nextSymbolStart = symbolStartSample(symbolCount + 1);
         }
      if(segPos >= segLen)                 // New fading sample
         {
         gPrevI = gNextI;  gPrevQ = gNextQ;
         nextFadingSample(&gNextI, &gNextQ);
         segPos = 0;
         fadePower = gPrevI*gPrevI + gPrevQ*gPrevQ;
         }
      frac = (float32_t)segPos*invSegLen;
      gI = gPrevI + (gNextI - gPrevI)*frac;
      gQ = gPrevQ + (gNextQ - gPrevQ)*frac;
      segPos++;

      // Tone frequency plus Doppler offset and drift
      fDoppler = dopplerOffset + dopplerRate*(float32_t)sampleSent/sampleRateHz;
      dphi = kp*(freqSync + (float32_t)tones[symbolCount]*toneSpacing + fDoppler);

      // Raised cosine ramps at start and end, as base class
      mag = magnitude;
      if(sampleSent < rampSamples)
         mag *= 0.5f*(1.0f - cosf(PI*(float32_t)sampleSent/(float32_t)rampSamples));
      else if((totalSamples - sampleSent) <= rampSamples)
         mag *= 0.5f*(1.0f - cosf(PI*(float32_t)(totalSamples - sampleSent - 1)/(float32_t)rampSamples));

      // sin and cos of the phase from the table, linear interpolation.
      // cos(phi) = sin(phi + 128 table units)
      index = (uint16_t)currentPhase;
      float32_t deltaPhase = currentPhase - (float32_t)index;
      s = sinTable512_f32[index] + (sinTable512_f32[index+1] - sinTable512_f32[index])*deltaPhase;
      indexC = (index + 128) & 511;
      c = sinTable512_f32[indexC] + (sinTable512_f32[indexC+1] - sinTable512_f32[indexC])*deltaPhase;

      // Im{ g * exp(j*phi) }
      blockOut->data[kk] = mag*(gI*s + gQ*c);

      currentPhase += dphi;
      while(currentPhase >= 512.0f)  currentPhase -= 512.0f;
      while(currentPhase < 0.0f)     currentPhase += 512.0f;

      if(++sampleSent >= totalSamples)
         {
         q65Transmit = false;
         symbolCount = 0;
         }
      }
   AudioStream_F32::transmit(blockOut);
   AudioStream_F32::release(blockOut);
   }

void RadioQ65ModulatorFading_F32::printQ65FadingInfo(void) {
   Serial.println("Q65 Fading (TEST ONLY)");
   Serial.print("Doppler Spread, Hz   = "); Serial.println(spread, 2);
   Serial.print("Spread Shape         = ");
   Serial.println(shape == Q65_SPREAD_GAUSS ? "Gaussian (FWHM)" : "Lorentzian (q65sim)");
   Serial.print("Rician K             = "); Serial.println(ricianK, 3);
   Serial.print("Doppler Offset, Hz   = "); Serial.println(dopplerOffset, 2);
   Serial.print("Doppler Rate, Hz/s   = "); Serial.println(dopplerRate, 4);
   Serial.print("Fading Rate, Hz      = "); Serial.println(fsFade, 2);
   Serial.print("Blocks per Fade Samp = "); Serial.println(decim);
   Serial.print("Fade Power |g|^2     = "); Serial.println(fadePower, 4);
   Serial.println("");
   }
