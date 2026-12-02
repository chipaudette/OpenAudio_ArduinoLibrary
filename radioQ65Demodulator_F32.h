/*
 * radioQ65Demodulator_F32.h   Bob Larkin, W7PUA 30 June 2026
 *
 * Q65 receive front end for the OpenAudio_ArduinoLibrary (F32 audio).
 * This is the audio-rate half of Q65 reception.  It decimates the audio
 * to 6 kHz and keeps the most recent few seconds in a ring buffer.  All
 * spectra, sync and decoding are done by RadioQ65Decoder, which is
 * called from loop() and reads the ring buffer.  This is the same split as
 * RadioFT8Demodulator_F32 (audio side) and the FT8Receive INO (decode
 * side), except that the Q65 decode side is a library class.
 *
 * Copyright (c) 2026  Bob Larkin
 *
 * License: GNU General Public License v3 (GPL v3).  See radioQ65Decoder.h.
 * 
 * Credits - This Q65 Receive Class exists because of the huge contribution
 * of the WSJT-X including the principal creators, Joe Taylor, K1JT;
 * Bill Somerville, G4WJS; Steve Franke, K9AN; and Nico Palermo, IV3NWV
 * and all those that have contributed to the project.  This class
 * is not original in concept or implementation as it sits upon the
 * 2026 version of the Open WSJT-X source code.  This implementation
 * was directed and specified by W7PUA but the details were crafted, for
 * the most part by Anthropic's Claude program.  W7PUA is the test person
 * for the program and takes responsibility for implementation errors! 
 * But, that in turn is limited by the above license!!
 *
 * NOTES:
 * 1 - Sample rate.  48 kHz and 96 kHz are supported.  48 kHz is decimated
 *     by 4 to 12 kHz and then by 2 to 6 kHz.  96 kHz first decimates by 2.
 *     The passband is 0 to 2800 Hz (ripple < 0.03 dB) and anything that
 *     would alias into it is down at least 76 dB.  So Q65 signals must lie
 *     between about 100 Hz and 2800 Hz, including all 65 tones.
 *
 * 2 - Block size.  Any block size is supported; the decimators work
 *     sample by sample.
 *
 * 3 - Ring buffer.  The 6 kHz samples are stored as int16_t with a scale
 *     of 16384 per unit, allowing 6 dB headroom over a full scale input.
 *     The default size is 32768 samples, 5.46 seconds and 64 kBytes.  This
 *     must cover any delay between the end of the receive period and
 *     the end of decode(), as the next period's samples accumulate in the
 *     ring while decoding.  The buffer is allocated by begin(), from the
 *     heap (RAM2 on Teensy 4.x).
 *
 * 4 - Timing.  This class keeps a running count of samples written, but no
 *     absolute time.  RadioQ65Decoder::startPeriod() reads that count
 *     at the start of each T/R period.
 *
 * 5 - Processor load is small, about 2.5 multiply-adds per 48 kHz input
 *     sample, plus the int16_t conversion.
 */

#ifndef _radioQ65demodulator_f32_h
#define _radioQ65demodulator_f32_h

#include "Arduino.h"
#include "AudioStream_F32.h"
#include "radioQ65Decoder.h"     // For Q65SampleRing

#define Q65_DEMOD_DEFAULT_RING  32768
#define Q65_DEC_STAGE_MAX_TAPS  123

class RadioQ65Demodulator_F32 : public AudioStream_F32 {
//GUI: inputs:1, outputs:0  //this line used for automatic generation of GUI node
//GUI: shortName: Q65demod
public:
   RadioQ65Demodulator_F32(void) : AudioStream_F32(1, inputQueueArray_f32) {
      setSampleRate_Hz(AUDIO_SAMPLE_RATE_EXACT);
      }

   RadioQ65Demodulator_F32(const AudioSettings_F32 &settings) :
             AudioStream_F32(1, inputQueueArray_f32) {
      setSampleRate_Hz(settings.sample_rate_Hz);
      }

   // Allocate the ring buffer.  _ringSize is rounded up to a power of 2,
   // minimum 8192.  Returns false if the memory is not available or the
   // sample rate is not supported.  Call once in setup().
   bool begin(uint32_t _ringSize = Q65_DEMOD_DEFAULT_RING);

   // Sets the sample rate used by this class only (48000 or 96000).
   // It does not change the system audio sample rate; use
   // AudioSettings_F32 for that.  Returns false if not supported.
   bool setSampleRate_Hz(const float32_t &fs_Hz);
   float32_t getSampleRate_Hz(void)  { return sampleRateHz; }

   // Pause or resume writing to the ring (default running).
   void enable(bool _run)  { running = _run; }

   // The ring buffer, for RadioQ65Decoder
   Q65SampleRing* getRing(void)  { return &ring; }

   // Total 6 kHz samples written since begin()
   uint32_t getSampleCount(void)  { return ring.count; }

   // Peak absolute 6 kHz value since the last call, 0.0 to 2.0.  For
   // setting the input level.  Q65 wants the noise well above the int16_t
   // resolution (peak > 0.001) and peaks below about 1.0.
   float32_t getPeak(void) {
      float32_t p = peak;
      peak = 0.0f;
      return p;
      }

   // True if the sample rate or block size is not supported
   bool getError(void)  { return errorFlag; }

   virtual void update(void);

private:
   audio_block_f32_t *inputQueueArray_f32[1];
   float32_t sampleRateHz = 48000.0f;
   bool      running = true;
   bool      errorFlag = false;
   uint8_t   stage0Used = 0;        // 1 for 96 kHz input
   volatile float32_t peak = 0.0f;
   Q65SampleRing ring = {NULL, 0, 0, 0, 16384.0f};

   // One decimating FIR stage.  hist[] holds two copies of the delay
   // line so that the newest nTaps samples are always contiguous.
   struct decStage {
      const float32_t *h;
      uint16_t nTaps;
      uint16_t M;                  // Decimation ratio
      uint16_t pos;                // Write position, 0 to nTaps-1
      uint16_t phase;              // Input count mod M
      float32_t hist[2*Q65_DEC_STAGE_MAX_TAPS];
      };
   decStage st0, st1, st2;

   void initStage(decStage *s, const float32_t *_h, uint16_t _n, uint16_t _M);
   // Push one sample; returns true and sets *out when an output is ready
   bool stagePush(decStage *s, float32_t x, float32_t *out);
   void writeRing(float32_t x);
};
#endif
