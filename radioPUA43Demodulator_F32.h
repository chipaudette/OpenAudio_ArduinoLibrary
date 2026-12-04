/*
 * radioPUA43Demodulator_F32.h
 *
 * PUA43 receiver for the OpenAudio_ArduinoLibrary (F32 audio).  See
 * radioPUA43Modulator_F32.h for the PUA43 mode.
 *
 * MIT License.  Copyright (c) 2026 Bob Larkin W7PUA.  See
 * radioPUA43Modulator_F32.h for the full license text.
 *
 * *** HOW IT WORKS ***
 * This follows the "Message Estimation" of the DSP-10 UHFA program.
 * 1 - The input is decimated to 6 kHz (48 or 96 kHz input).
 * 2 - In each 2 second slot, the power is measured at the 43 tone
 *     frequencies and at the 44 points halfway between them, which carry
 *     noise only.  The bins are 1/4 of the tone spacing wide (2.34, 4.69
 *     or 9.38 Hz), as in the DSP-10, so a small frequency error does not
 *     matter.  Hann windowed transforms with 50% overlap cover 15 ms to
 *     1.95 s of each slot.  These are running sums, a few per sample, so
 *     the load is spread evenly and is small.
 * 3 - The noise at each tone is the average of its two neighbors, averaged
 *     over many slots.  Each tone power is divided by its noise, so a
 *     tone with noise only gives about 1.0 and the receiver gain and noise
 *     slope do not matter.
 * 4 - The stir for the minute is removed and the 43 values are added
 *     into the "pile" for that character position, 14 or 28 of them.
 *     The piles grow, minute after minute, until cleared.  There is no
 *     threshold: a weak signal just takes more minutes.
 * 5 - For each position, the largest pile value is the most likely
 *     character and the next largest the second most likely.  How far
 *     each stands above the other 41, in standard deviations of those 41,
 *     is z, the confidence.  The DSP-10 showed this as dim, normal and
 *     bold characters; here it is level 0, 1 and 2.  In simulation, with
 *     the default thresholds of z = 4 and 6, the best character was right
 *     about 23% of the time at level 0, 75% at level 1 and 99.8% at
 *     level 2.  With noise alone, z of the best is usually 2 to 3.5.
 * 6 - From 56 to 59.7 s the 375 Hz ID/tuning tone, if sent, is measured
 *     over +/-40 points around 375 Hz and added to a tuning trace, from
 *     which the frequency error is estimated.
 *
 * *** USE ***
 * The INO keeps UT time.  At the top of each minute that it receives, it
 * calls  startMinute(minuteOfDay),  minuteOfDay = 60*hour + minute, UT.
 * For EME, call it at the top of the minute plus the path delay (about
 * 2.5 s), still with the minute of the transmission.  The class then
 * measures the 28 slots and the tuning period, and stops.  After each slot,
 * available() becomes true and getResults() gives the current estimate.
 * Changing the spacing, length or base frequency clears the piles.
 *
 * *** CPU AND MEMORY ***
 * About 5 million floating point operations per second for the
 * transforms, plus the decimation, a few percent of a Teensy 4.x.
 * About 22 kB of RAM.
 *
 * This implementation was directed, specified and tested by W7PUA, with
 * the details crafted for the most part by Anthropic's Claude.  W7PUA
 * takes responsibility for any errors.
 */

#ifndef _radioPUA43demodulator_f32_h
#define _radioPUA43demodulator_f32_h

#include "Arduino.h"
#include "AudioStream_F32.h"
#include "radioPUA43Common.h"
#include <math.h>

#define PUA43_FS_DEC          6000.0f   // Internal sample rate
#define PUA43_NTONE             43      // Tone frequencies
#define PUA43_NNOISE            44      // Noise points, halfway between tones
#define PUA43_NMSGF   (PUA43_NTONE + PUA43_NNOISE)
#define PUA43_TUNE_POINTS       81      // Tuning trace points
#define PUA43_NFREQ_MAX         87      // Max of PUA43_NMSGF and PUA43_TUNE_POINTS
#define PUA43_WIN_MAX         2560      // Window length for A spacing
#define PUA43_DEC_MAX_TAPS     123

// Receive state
#define PUA43_RX_IDLE  0
#define PUA43_RX_MSG   1      // Slots 0 to 27
#define PUA43_RX_TUNE  2      // 56 to 59.65 s

// The receive results, from getResults()
struct pua43Result {
   uint8_t   length;                    // 14 or 28 positions
   char      spacing;                   // 'A', 'B' or 'C'
   char      best[PUA43_MAX_LENGTH+1];  // Most likely character, each position
   char      second[PUA43_MAX_LENGTH+1];// Second most likely
   uint8_t   level[PUA43_MAX_LENGTH];   // Confidence of best: 0 low, 1, 2 high
   uint8_t   level2[PUA43_MAX_LENGTH];  // Confidence of second
   float32_t z[PUA43_MAX_LENGTH];       // Best, std devs above the other 41
   float32_t z2[PUA43_MAX_LENGTH];      // Second, std devs above the other 41
   float32_t ratio_dB[PUA43_MAX_LENGTH];// Best / mean of the 43, dB (DSP-10 "S+N/AvS+N")
   float32_t snr2500[PUA43_MAX_LENGTH]; // Estimated SNR of best, dB in 2500 Hz
   uint32_t  count[PUA43_MAX_LENGTH];   // Slots added into each position
   uint32_t  nMessages;                 // Complete messages integrated
   float32_t integrationGain_dB;        // 5*log10(nMessages), as the DSP-10
   uint32_t  nMinutes;                  // Minutes received since clear
   float32_t noiseSigmaRatio;           // Noise spread over the 43 tones / mean
   uint8_t   stir;                      // R for the minute being received
   int8_t    slot;                      // Last slot measured, 0-27, 28 tuning, -1 none
   // Tuning trace
   uint32_t  tuneCount;                 // Tuning periods added
   float32_t tuneCenter_Hz;             // Center of the trace (375 Hz)
   float32_t tuneStep_Hz;               // Point spacing
   float32_t tune_dB[PUA43_TUNE_POINTS];// Trace, dB relative to its mean
   float32_t tunePeak_dB;               // Highest point, dB above the mean
   float32_t freqError_Hz;              // Interpolated peak - tuneCenter_Hz
   };

class RadioPUA43Demodulator_F32 : public AudioStream_F32 {
//GUI: inputs:1, outputs:0  //this line used for automatic generation of GUI node
//GUI: shortName: PUA43demod
public:
   RadioPUA43Demodulator_F32(void) : AudioStream_F32(1, inputQueueArray_f32) {
      setSampleRate_Hz(AUDIO_SAMPLE_RATE_EXACT);
      setupMode();
      }

   RadioPUA43Demodulator_F32(const AudioSettings_F32 &settings) :
             AudioStream_F32(1, inputQueueArray_f32) {
      setSampleRate_Hz(settings.sample_rate_Hz);
      setupMode();
      }

   // ----------------  Receive control  ----------------

   // Start receiving a minute.  _minuteOfDay is 60*hour + minute, UT, of
   // the transmission, 0 to 1439.  Call at the top of the minute (plus the
   // path delay for EME).  A minute in progress is abandoned.  Returns
   // false if out of range.
   bool startMinute(uint16_t _minuteOfDay);
   // Stop receiving now; the piles are kept.
   void stopReceive(void)  { state = PUA43_RX_IDLE; }
   // True from startMinute() to the end of the tuning period, 59.7 s
   bool busy(void)  { return state != PUA43_RX_IDLE; }

   // True once after each slot is measured (and each tuning period)
   bool available(void)  { bool a = newData; newData = false; return a; }

   // Copy the current estimate into *_r
   void getResults(pua43Result* _r);

   // Clear the piles (the message estimate) and the minute count
   void clearIntegration(void);
   // Clear the tuning trace
   void clearTuning(void);

   // ----------------  Mode  ----------------
   // Each clears the piles and the noise average.
   bool setSpacing(char _spacing);              // 'A', 'B', 'C'
   bool setSpacing(int _spacing);               // 0, 1, 2
   char getSpacingChar(void)  { return (char)('A' + spacing); }
   bool setLength(uint8_t _length);             // 14 or 28
   uint8_t getLength(void)  { return length; }
   void setBaseFrequency(float32_t _f0);        // Default 450 Hz
   float32_t getBaseFrequency(void)  { return baseHz; }
   void setTuningFrequency(float32_t _f);       // Default 375 Hz
   float32_t getTuningFrequency(void)  { return tuneHz; }
   void getModeName(char* _s);                  // "PUA43-A14", 10 chars

   // ----------------  Adjustments  ----------------
   // Slots in the noise average (time constant).  Default 300 slots,
   // 10 minutes of receiving.  10 to 10000.
   void setNoiseAverage(uint16_t _n)  { noiseN = (_n < 10) ? 10 : ((_n > 10000) ? 10000 : _n); }
   // Confidence thresholds, z values for level 1 and level 2.
   // Defaults 4.0 and 6.0.
   void setConfidenceLevels(float32_t _z1, float32_t _z2) {
      if(_z1 > 0.0f && _z2 >= _z1)  { conf1 = _z1;  conf2 = _z2; }
      }

   // Sample rate for this class only, 48000 or 96000.  Normally set by
   // AudioSettings_F32.  Returns false if not supported.
   bool setSampleRate_Hz(const float32_t &fs_Hz);
   bool getError(void)  { return errorFlag; }

   // Peak absolute 6 kHz value since the last call, for setting the input
   // level.  With receiver noise only, about 0.05 to 0.3 is good.
   float32_t getPeak(void)  { float32_t p = peak; peak = 0.0f; return p; }

   // Stir of the minute being received
   uint8_t getStir(void)  { return stirR; }
   // Slot being measured, 0-27, 28 for the tuning period, -1 if idle
   int16_t getSlotNumber(void)  { return (state == PUA43_RX_IDLE) ? -1 : (int16_t)slot; }

   void printInfo(void);

   virtual void update(void);

private:
   audio_block_f32_t *inputQueueArray_f32[1];
   float32_t sampleRateHz = 48000.0f;
   bool      errorFlag = false;
   uint8_t   stage0Used = 0;
   volatile float32_t peak = 0.0f;

   // Mode
   uint8_t   spacing = PUA43_SPACING_A;
   uint8_t   length = 14;
   float32_t baseHz = PUA43_BASE_HZ;
   float32_t tuneHz = PUA43_TUNE_HZ;
   float32_t conf1 = 4.0f;
   float32_t conf2 = 6.0f;
   uint16_t  noiseN = 300;

   // Transform setup, from setupMode()
   uint16_t  winN = 2560;               // Window length, 6 kHz samples
   uint16_t  hop = 1280;                // winN/2
   float32_t binHz = 2.34375f;          // 6000/winN, = spacing/4
   float32_t window[PUA43_WIN_MAX];     // Hann
   float32_t winPower = 960.0f;         // Sum of window^2
   float32_t cMsg[PUA43_NMSGF], sMsg[PUA43_NMSGF];          // Rotor steps
   float32_t cTune[PUA43_TUNE_POINTS], sTune[PUA43_TUNE_POINTS];

   // Measurement state, used in update()
   volatile uint8_t state = PUA43_RX_IDLE;
   volatile bool startPending = false;
   volatile bool newData = false;
   uint16_t  pendingMinute = 0;
   uint8_t   stirR = 0;
   uint8_t   slot = 0;
   uint32_t  slotSample = 0;            // 6 kHz samples into the slot
   uint32_t  slotLen = 12000;           // 2 s, or 4 s for the tuning period
   uint32_t  t0 = 90;                   // First window start, 15 ms
   uint32_t  t1 = 11700;                // Last window end, 1.95 s (3.65 s tuning)
   uint8_t   nF = PUA43_NMSGF;          // Frequencies in use
   float32_t *cStep = cMsg, *sStep = sMsg;
   float32_t rotC[PUA43_NFREQ_MAX], rotS[PUA43_NFREQ_MAX];
   struct winBank {
      uint32_t start;                   // Slot sample of this window's start
      uint16_t n;                       // Samples into the window
      bool     active;
      float32_t re[PUA43_NFREQ_MAX], im[PUA43_NFREQ_MAX];
      };
   winBank bank[2];
   float32_t slotPow[PUA43_NFREQ_MAX];  // Sum of window powers this slot
   uint16_t  nWin = 0;                  // Windows summed this slot

   // Integration (the "piles"), noise and tuning
   float32_t pile[PUA43_MAX_LENGTH][PUA43_NUM_SYMBOLS];
   uint32_t  pileCount[PUA43_MAX_LENGTH];
   float32_t noiseAvg[PUA43_NTONE];
   uint32_t  noiseCount = 0;
   uint32_t  minutes = 0;
   float32_t tuneSum[PUA43_TUNE_POINTS];
   uint32_t  tuneCount = 0;
   int8_t    lastSlot = -1;

   // Decimation, 48 (or 96) kHz to 6 kHz, as RadioQ65Demodulator_F32
   struct decStage {
      const float32_t *h;
      uint16_t nTaps;
      uint16_t M;
      uint16_t pos;
      uint16_t phase;
      float32_t hist[2*PUA43_DEC_MAX_TAPS];
      };
   decStage st0, st1, st2;
   void initStage(decStage *s, const float32_t *_h, uint16_t _n, uint16_t _M);
   bool stagePush(decStage *s, float32_t x, float32_t *out);

   void setupMode(void);
   void beginSlot(void);
   void sample6k(float32_t x);
   void endSlot(void);
   void endMsgSlot(void);
   void endTunePeriod(void);
};
#endif
