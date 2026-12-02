/*
 * radioQ65Modulator_F32.h
 *
 * Q65 transmit modulator for the OpenAudio_ArduinoLibrary (F32 audio).
 * Generates the WSJT-X Q65 waveform: 85 symbols of 65-FSK, phase continuous,
 * with one sync tone (tone 0) and 64 data tones (tones 1 to 64).
 *
 * Modeled on radioFT8Modulator_F32 by Bob Larkin W7PUA.
 *
 * Copyright (c) 2026   Bob Larkin
 * Portions Copyright (c) 2018 Karlis Goba (77-bit message packing, see
 * radioFT8Modulator_F32.h)
 *
 * Permission is hereby granted, free of charge, to any person obtaining a copy
 * of this software and associated documentation files (the "Software"), to deal
 * in the Software without restriction, including without limitation the rights
 * to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
 * copies of the Software, and to permit persons to whom the Software is
 * furnished to do so, subject to the following conditions:
 *
 * The above copyright notice and this permission notice shall be included in
 * all copies or substantial portions of the Software.
 *
 * THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
 * IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
 * FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
 * AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
 * LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
 * OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN
 * THE SOFTWARE.
 *
 * *** CREDITS / REFERENCE ***
 * Q65 was designed by Joe Taylor K1JT and Nico Palermo IV3NWV and is defined
 * by the WSJT-X source, https://github.com/wsjtx/wsjtx (GPL v3), in
 * particular:
 *   lib/qra/q65/genq65.f90              message -> 85 channel tones
 *   lib/qra/q65/q65_encoding_modules.f90 GF(64) generator matrix, CRC-12
 *   lib/qra/q65/q65.c                   CRC-12 (poly 0xF01), puncturing
 *   widgets/mainwindow.cpp              nsps per T/R period, tone spacing
 *   Modulator/Modulator.cpp             start delay, phase continuous FSK
 * The protocol constants used here (sync pattern, generator matrix, CRC
 * polynomial, symbol rates) are taken from those files.
 * 
 * Author note: This Q65 Receive Class exists because of the huge
 * contribution of the WSJT-X listed above
 * and all those that have contributed to the project.  This class
 * is not original in concept or implementation as it sits upon the
 * 2026 version of the Open WSJT-X source code.  This implementation
 * was directed and specified by W7PUA but the details were crafted, for
 * the most part by Anthropic's Claude program.  W7PUA is the test person
 * for the program and takes responsibility for implementation errors! 
 * But, that in turn is limited by the above license!!
 *
 *
 * NOTES:
 * 1 - Q65 signal.  85 symbols: 22 sync symbols (tone 0) at fixed positions
 *     and 63 data symbols (tones 1-64).  The 77-bit message, padded to 78 bits,
 *     is 13 GF(64) symbols.  A 12-bit CRC adds 2 symbols, and the (65,15)
 *     QRA code adds 50 parity symbols.  The 2 CRC symbols are not sent
 *     (punctured), leaving 13 + 50 = 63 data symbols.
 *
 * 2 - T/R period and symbol rate (WSJT-X, 12 kHz sample rate basis):
 *       Period  nsps   Baud      Tx time
 *        15 s   1800   6.667 Hz  12.75 s
 *        30 s   3600   3.333 Hz  25.50 s
 *        60 s   7200   1.667 Hz  51.00 s
 *       120 s  16000   0.750 Hz 113.33 s
 *       300 s  41472   0.289 Hz 293.76 s
 *
 * 3 - Submodes A, B, C, D, E multiply the tone spacing by 1, 2, 4, 8, 16.
 *     Tone spacing = 2^submode * baud.  Occupied bandwidth = 65 * spacing.
 *
 * 4 - Frequency.  The frequency set by setSyncFrequency() / frequency() is
 *     that of the sync tone, tone 0.  This matches the WSJT-X "Tx" audio
 *     frequency.  Data tone k (1 to 64) is at f0 + k*toneSpacing.
 *
 * 5 - Timing.  Like the FT8 class, this class does not keep absolute time.
 *     Call sendData() at the moment the transmission should start; output
 *     starts with the next 128-sample block.  WSJT-X starts Q65 audio
 *     0.5 sec into the T/R period for 15 and 30 s, and 1.0 sec for 60,
 *     120 and 300 s.  getTxDelay_ms() returns that value for use by the INO.
 *     This class does not control PTT.
 *
 * 6 - Sample rate.  Any sample rate can be used. Symbol boundaries are
 *     computed exactly in integer arithmetic, so no timing drift
 *     accumulates even when nsps*fs/12000 is not an integer.
 *
 * 7 - Waveform.  As in WSJT-X, the FSK is phase continuous with no
 *     frequency smoothing.  A raised cosine amplitude ramp (default 20 ms,
 *     set by setRampTime_ms()) at the start and end avoids key clicks.
 *
 * 8 - Messages.  The 77-bit message packing is the same as FT8 and is the
 *     same code used in radioFT8Modulator_F32 (Karlis Goba's ft8_lib).
 *     Standard messages (two calls plus grid/report/RRR/RR73/73,
 *     including "CQ <call> <grid>") and free text up to 13 characters are
 *     supported.  Other types, such as hashed or compound calls, fall back
 *     to free text.  To send tones built elsewhere, use getTones() and
 *     sendData(NULL, 2).
 */

#ifndef _radioQ65modulator_f32_h
#define _radioQ65modulator_f32_h

#include "Arduino.h"
#include "AudioStream_F32.h"
#include <math.h>

#define Q65_NUM_SYMBOLS   85     // Channel symbols
#define Q65_NUM_SYNC      22     // Sync symbols, tone 0
#define Q65_NUM_DATA      63     // Data symbols, tones 1 to 64

// Submodes
#define Q65_SUBMODE_A  0
#define Q65_SUBMODE_B  1
#define Q65_SUBMODE_C  2
#define Q65_SUBMODE_D  3
#define Q65_SUBMODE_E  4

class RadioQ65Modulator_F32 : public AudioStream_F32 {
//GUI: inputs:0, outputs:1  //this line used for automatic generation of GUI node
//GUI: shortName: Q65modulator
public:
   RadioQ65Modulator_F32(void) :  AudioStream_F32(0, NULL) {
      setSampleRate_Hz(AUDIO_SAMPLE_RATE_EXACT);
      }

   RadioQ65Modulator_F32(const AudioSettings_F32 &settings) :  AudioStream_F32(0, NULL) {
      setSampleRate_Hz(settings.sample_rate_Hz);
      }

   // ----------------  Transmit control  ----------------

   // Put an ASCII message (WSJT-X style, upper case) into the Q65
   // tones and start transmitting.  Returns true if successful, false
   // if a transmission is already in progress.
   // _specialCase==0: Pack message, generate tones and transmit.
   // _specialCase==1: Pack message and generate tones only, no transmit.
   //                  Results are in getPayload() and getTones().
   // _specialCase==2: Transmit the current tones[] without packing
   //                  (_data is ignored and may be NULL).
   bool sendData(const char* _data, int16_t _specialCase = 0);

   // Is transmission active?
   bool Q65TransmitBusy(void)  { return q65Transmit; }

   // Stop transmission immediately (no ramp down).
   void cancelTransmit(void)  { q65Transmit = false; }

   // Current symbol being sent, 0 to 84.  -1 if idle.
   int16_t getSymbolNumber(void) {
      return q65Transmit ? (int16_t)symbolCount : -1;
      }

   // ----------------  Parameters, set and get  ----------------

   // Sync tone frequency (tone 0), Hz.  May be changed at any time; the
   // change takes effect at the next symbol.
   void setSyncFrequency(float32_t _f0) {
      if(_f0 < 0.0f) _f0 = 0.0f;
      freqSync = _f0;
      }
   float32_t getSyncFrequency(void)  { return freqSync; }

   // Same as setSyncFrequency(), for consistency with the FT8 class.
   void frequency(float32_t _f0)  { setSyncFrequency(_f0); }

   // T/R period in seconds: 15, 30, 60, 120 or 300.  Returns false, and makes no
   // change, if the value is not supported or a transmission is active.
   bool setPeriod(uint16_t _seconds) {
      if(q65Transmit) return false;
      switch(_seconds)
         {
         case 15:   nsps = 1800;  break;
         case 30:   nsps = 3600;  break;
         case 60:   nsps = 7200;  break;
         case 120:  nsps = 16000; break;
         case 300:  nsps = 41472; break;
         default:   return false;
         }
      periodSec = _seconds;
      return true;
      }
   uint16_t getPeriod(void)  { return periodSec; }

   // Submode 0 to 4 (A to E), or use Q65_SUBMODE_A etc.  Returns false, and
   // makes no change, if out of range or a transmission is active.
   bool setSubmode(int _submode) {
      if(q65Transmit || _submode < 0 || _submode > 4) return false;
      submode = _submode;
      return true;
      }
   // Also accepts 'A' to 'E' (or 'a' to 'e').
   bool setSubmode(char _submode) {
      if(_submode >= 'a' && _submode <= 'e') _submode -= ('a' - 'A');
      if(_submode < 'A' || _submode > 'E') return false;
      return setSubmode((int)(_submode - 'A'));
      }
   uint16_t getSubmode(void)      { return submode; }
   char getSubmodeChar(void)      { return (char)('A' + submode); }

   // Output peak amplitude, so output ranges -a to +a.
   void amplitude(float32_t a) {
      if (a < 0.0f)  a = 0.0f;
      magnitude = a;
      }
   void setAmplitude(float32_t a)  { amplitude(a); }
   float32_t getAmplitude(void)    { return magnitude; }

   // Raised cosine ramp at start and end, ms.  0 for none.  Limited to 100 ms.
   void setRampTime_ms(float32_t _ms) {
      if(q65Transmit) return;
      if(_ms < 0.0f)   _ms = 0.0f;
      if(_ms > 100.0f) _ms = 100.0f;
      rampTime_ms = _ms;
      rampSamples = (uint32_t)(0.5f + 0.001f*rampTime_ms*sampleRateHz);
      }
   float32_t getRampTime_ms(void)  { return rampTime_ms; }

   // Sets the sample rate used by this class only.  It does not change the
   // system audio sample rate; use AudioSettings_F32 for that.
   void setSampleRate_Hz(const float32_t &fs_Hz) {
      if(q65Transmit) return;
      sampleRateHz = fs_Hz;
      fsInt = (uint32_t)(0.5f + fs_Hz);
      kp = 512.0f/sampleRateHz;
      rampSamples = (uint32_t)(0.5f + 0.001f*rampTime_ms*sampleRateHz);
      }
   float32_t getSampleRate_Hz(void)  { return sampleRateHz; }

   // ----------------  Derived values (read only)  ----------------

   float32_t getBaud(void)              { return 12000.0f/(float32_t)nsps; }
   float32_t getToneSpacing_Hz(void)    { return (float32_t)(1<<submode)*12000.0f/(float32_t)nsps; }
   float32_t getBandwidth_Hz(void)      { return 65.0f*getToneSpacing_Hz(); }
   float32_t getSymbolTime_s(void)      { return (float32_t)nsps/12000.0f; }
   float32_t getTxDuration_s(void)      { return Q65_NUM_SYMBOLS*(float32_t)nsps/12000.0f; }
   // WSJT-X audio start delay into the T/R period, ms.
   uint16_t  getTxDelay_ms(void)        { return (nsps <= 3600) ? 500 : 1000; }
   // Mode name as WSJT-X shows it, e.g. "Q65-30A"
   void getModeName(char* _s) {   // _s needs 9 characters
      sprintf(_s, "Q65-%d%c", (int)periodSec, getSubmodeChar());
      }

   // Pointer to 10 bytes holding the 77-bit payload (MSB first)
   uint8_t* getPayload(void)  { return packedPayload; }

   // Pointer to the 85 channel tones, 0 (sync) to 64
   uint8_t* getTones(void)    { return tones; }

   // Pointer to the 63 data symbols (0 to 63), before sync insertion.
   uint8_t* getCodeword(void) { return codeword63; }

   // Diagnostic print to Serial
   void printQ65TransmitInfo(void);

   virtual void update(void);

protected:
   float32_t sampleRateHz = AUDIO_SAMPLE_RATE_EXACT;
   uint32_t  fsInt = 44100;
   float32_t kp = 512.0f/AUDIO_SAMPLE_RATE_EXACT;  // Phase units per Hz per sample
   float32_t freqSync = 1000.0f;
   float32_t magnitude = 1.0f;
   float32_t rampTime_ms = 20.0f;
   uint32_t  rampSamples = 882;
   uint16_t  periodSec = 30;
   uint32_t  nsps = 3600;          // Samples per symbol at 12 kHz
   uint16_t  submode = 0;          // 0=A to 4=E

   volatile bool q65Transmit = false;
   uint32_t  symbolCount = 0;      // 0 to 84
   uint32_t  sampleSent = 0;       // Samples since start of transmission
   uint32_t  nextSymbolStart = 0;  // Sample number where next symbol starts
   uint32_t  totalSamples = 0;     // Samples in whole transmission
   float32_t currentPhase = 0.0f;  // 0 to 512, sine table units
   float32_t dphi = 0.0f;          // Phase increment for current symbol

   uint8_t packedPayload[10];
   uint8_t codeword63[Q65_NUM_DATA];
   uint8_t tones[Q65_NUM_SYMBOLS];

   // Sample number where symbol _k starts, exact for any sample rate
   uint32_t symbolStartSample(uint32_t _k) {
      return (uint32_t)(((uint64_t)_k * (uint64_t)nsps * (uint64_t)fsInt) / 12000ULL);
      }
   void setSymbolFrequency(void) {
      float32_t f = freqSync + (float32_t)tones[symbolCount]*getToneSpacing_Hz();
      dphi = kp*f;
      }

   // ---- Q65 encoding (q65Encode.cpp section of the .cpp) ----
   void genq65(const uint8_t *payload, uint8_t *itone);
   static uint8_t gf64Mult(uint8_t a, uint8_t b);
   static void q65Crc12(const uint8_t *x, int sz, uint8_t *y);

   // ---- 77-bit message packing (same as FT8, from ft8_lib) ----
   int32_t pack28(const char *callsign);
   uint16_t packgrid(const char *grid4);
   int pack77_1(const char *msg, uint8_t *b77);
   void packtext77(const char *text, uint8_t *b77);
   int pack77(const char *msg, uint8_t *c77);
   static bool starts_with(const char *string, const char *prefix);
   static bool is_digit(char c);
   static bool is_letter(char c);
   static bool in_range(char c, char min, char max);
   static bool equals(const char *string1, const char *string2);
   static int  char_index(const char *string, char c);
   static int  dd_to_int(const char *str, int length);
};
#endif
