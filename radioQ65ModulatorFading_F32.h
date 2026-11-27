/*
 * radioQ65ModulatorFading_F32.h
 *
 * TEST ONLY.  Q65 modulator with simulated Rayleigh (or Rician) fading and
 * Doppler spread, such as a microwave signal scattered from an aircraft.
 * For on-the-air use, use RadioQ65Modulator_F32.
 *
 * This class is derived from RadioQ65Modulator_F32. It uses that class's
 * message packing, Q65 encoding, and all of its set/get functions.  Only
 * update() is different, and fading controls are added.
 *
 * License: MIT License. Use at your own risk. See radioQ65Modulator_F32.h
 *
 * *** THE FADING MODEL ***
 * A large scatterer, many wavelengths in size, returns the sum of many
 * reflections with random phases.  The sum is a complex Gaussian gain
 * g(t), so the signal amplitude |g| is Rayleigh distributed and the power
 * |g|^2 is exponentially distributed (chi-square, 2 degrees of freedom).
 * The motion of the scatterer makes g(t) change at a rate set by the
 * Doppler spread, which is the width of the power spectrum of g(t).
 *
 * The transmitted signal is Im{ g(t) * exp(j*phi(t)) }, where phi(t) is
 * the phase of the Q65 FSK. With g=1 this is exactly the output of
 * RadioQ65Modulator_F32.
 * E{|g|^2} = 1, so the average power, and so the average SNR, is the same
 * as without fading.
 *
 * g(t) is made by passing complex white Gaussian noise through a
 * 255-tap FIR filter whose frequency response is the square root of the
 * Doppler power spectrum.  The filter runs at a low rate, one sample
 * every D audio blocks, with D chosen so this rate is at least 16 times
 * the spread.  g(t) is linearly interpolated between these samples.  The
 * cost is about 500 multiplies every D blocks, plus a few per audio
 * sample.
 *
 * Doppler spectrum shapes, set by setSpreadShape():
 *  Q65_SPREAD_GAUSS    Gaussian power spectrum.  The spread is its full
 *                      width at half power (-3 dB).  Default.
 *  Q65_SPREAD_LORENTZ  Truncated Lorentzian, the same as WSJT-X q65sim.f90.
 *                      The spread here means the same as the q65sim
 *                      "fspread" parameter: the full width out to the cutoff.
 *                      Its half power width is about 0.3 times the spread.
 *                      Use this to compare with the WSJT-X simulator.
 *
 * Other controls:
 *  setRicianK(K)       Ratio of steady (specular) to scattered power.
 *                      0 (default) is pure Rayleigh.
 *  setDopplerOffset_Hz Frequency offset of the whole signal, Hz.
 *  setDopplerRate_HzPerSec  Linear frequency drift during each
 *                      transmission, Hz/s.  An aircraft crossing the
 *                      path changes the scatter Doppler with time.
 *  setSeed()           Random seed, for repeatable tests.
 *
 * Each transmission starts with a new, independent fading history.
 */

#ifndef _radioQ65modulatorfading_f32_h
#define _radioQ65modulatorfading_f32_h

#include "radioQ65Modulator_F32.h"

#define Q65_SPREAD_GAUSS    0
#define Q65_SPREAD_LORENTZ  1
#define Q65_FADE_NTAPS      255

class RadioQ65ModulatorFading_F32 : public RadioQ65Modulator_F32 {
//GUI: inputs:0, outputs:1  //this line used for automatic generation of GUI node
//GUI: shortName: Q65modFading
public:
   RadioQ65ModulatorFading_F32(void) : RadioQ65Modulator_F32() {
      blockLen = AUDIO_BLOCK_SAMPLES;
      designFadingFilter();
      }

   RadioQ65ModulatorFading_F32(const AudioSettings_F32 &settings) :
              RadioQ65Modulator_F32(settings) {
      blockLen = settings.audio_block_samples;
      designFadingFilter();
      }

   // Same as RadioQ65Modulator_F32::sendData(), plus a new fading history
   bool sendData(const char* _data, int16_t _specialCase = 0);

   // Same as the base class, and redesigns the fading filter
   void setSampleRate_Hz(const float32_t &fs_Hz) {
      if(q65Transmit) return;
      RadioQ65Modulator_F32::setSampleRate_Hz(fs_Hz);
      designFadingFilter();
      }

   // Doppler spread, Hz, 0 to 50.  0 turns fading off (steady signal).
   // Returns false, and makes no change, during a transmission.
   bool setDopplerSpread_Hz(float32_t _spread) {
      if(q65Transmit) return false;
      if(_spread < 0.0f)  _spread = 0.0f;
      if(_spread > 50.0f) _spread = 50.0f;
      spread = _spread;
      designFadingFilter();
      return true;
      }
   float32_t getDopplerSpread_Hz(void)  { return spread; }

   // Q65_SPREAD_GAUSS or Q65_SPREAD_LORENTZ. Returns false during
   // a transmission.
   bool setSpreadShape(uint16_t _shape) {
      if(q65Transmit || _shape > 1) return false;
      shape = _shape;
      designFadingFilter();
      return true;
      }
   uint16_t getSpreadShape(void)  { return shape; }

   // Rician K factor, steady power / scattered power. 0 = Rayleigh.
   void setRicianK(float32_t _K) {
      if(_K < 0.0f) _K = 0.0f;
      ricianK = _K;
      kSteady  = sqrtf(_K/(_K + 1.0f));
      kScatter = sqrtf(1.0f/(_K + 1.0f));
      }
   float32_t getRicianK(void)  { return ricianK; }

   // Frequency offset added to all tones, Hz
   void setDopplerOffset_Hz(float32_t _f)  { dopplerOffset = _f; }
   float32_t getDopplerOffset_Hz(void)     { return dopplerOffset; }

   // Frequency drift, Hz/s, from the start of each transmission
   void setDopplerRate_HzPerSec(float32_t _r)  { dopplerRate = _r; }
   float32_t getDopplerRate_HzPerSec(void)     { return dopplerRate; }

   void setSeed(uint32_t _seed)  { rngState = (_seed == 0) ? 1 : _seed; }

   // Present fading power gain |g|^2, for display. Average is 1.0
   float32_t getFadePower(void)  { return fadePower; }

   // Rate of the fading filter, Hz, and audio blocks per fading sample
   float32_t getFadingSampleRate_Hz(void)  { return fsFade; }
   uint32_t  getFadingDecimation(void)     { return decim; }

   void printQ65FadingInfo(void);

   virtual void update(void);

private:
   uint32_t  blockLen = 128;
   float32_t spread = 10.0f;          // Hz
   uint16_t  shape = Q65_SPREAD_GAUSS;
   float32_t ricianK = 0.0f;
   float32_t kSteady = 0.0f;
   float32_t kScatter = 1.0f;
   float32_t dopplerOffset = 0.0f;
   float32_t dopplerRate = 0.0f;
   uint32_t  rngState = 0x1234567;

   uint32_t  decim = 1;               // Audio blocks per fading sample
   float32_t fsFade = 375.0f;         // Fading filter sample rate, Hz
   uint32_t  segLen = 128;            // Audio samples per fading sample
   uint32_t  segPos = 0;
   float32_t invSegLen = 1.0f/128.0f;

   float32_t hFade[Q65_FADE_NTAPS];   // FIR taps, sum of squares = 1
   float32_t dlI[Q65_FADE_NTAPS];     // FIR delay line, circular
   float32_t dlQ[Q65_FADE_NTAPS];
   uint16_t  dlIndex = 0;
   float32_t gPrevI = 1.0f, gPrevQ = 0.0f;  // Fading gain at segment start
   float32_t gNextI = 1.0f, gNextQ = 0.0f;  // and at segment end
   volatile float32_t fadePower = 1.0f;

   void designFadingFilter(void);
   void resetFading(void);
   void nextFadingSample(float32_t* gI, float32_t* gQ);
   float32_t uniformRand(void);       // (0, 1]
   void gaussPair(float32_t* x, float32_t* y);  // Each N(0, 1/2)
};
#endif
