/*
 * radioPUA43Modulator_F32.h
 *
 * PUA43 transmit modulator for the OpenAudio_ArduinoLibrary (F32 audio).
 *
 * Copyright (c) 2026   Bob Larkin W7PUA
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
 * *** THE PUA43 MODE ***
 * PUA43 is the very slow, very weak signal mode of the DSP-10 2-meter
 * transceiver, defined by "Technical Specification - PUA43 Mode", Bob
 * Larkin W7PUA, 2001,  http://www.janbob.com/electron/dsp10/PUA43_1.TXT
 * and the DSP-10 UHFA program (U_CODE.C), which is followed here where
 * the two differ.  See also http://www.janbob.com/electron/dsp10/dsp10.htm
 *
 * - A message is 14 or 28 characters, sent one character every 2 seconds
 *   from the top of the UT minute.  A 28 character message fills 0 to 56
 *   seconds.  A 14 character message is sent twice, at 0 and 28 seconds.
 *   56 to 60 seconds is for an ID or tuning tone, which this class does
 *   not send (use radioCWModulator_F32).
 * - Each character is one of 43 symbols, S = 0 to 42: the digits, the
 *   letters and . , space / # ? $.  It is sent as a single tone, number
 *   k = mod43(S - R), at F0 + k*spacing, where F0 is 450 Hz and R is the
 *   "stir" for that minute of the UT day (table UHFA_43A.RND).  The stir
 *   moves the tones about from minute to minute to break up coherent
 *   interference.
 * - The spacing is 9.375 (A), 18.75 (B) or 37.5 Hz (C).  The full mode
 *   name gives spacing and length, such as PUA43-B28.
 * - Each tone is keyed on with a rise time of 10 ms or less and stays on
 *   for at least 1.9 s.
 * - The receiver knows the time and frequency, so there is no sync.  The
 *   two stations must agree on time (30 ms) and frequency (0.5, 1 or 2 Hz
 *   for A, B, C) beforehand.  That lets the receiver integrate over as many
 *   minutes as it takes, with no threshold.
 *
 * *** USE ***
 * The INO keeps UT time.  At the top of each minute that it transmits,
 * it calls  startMinute(minuteOfDay),  where minuteOfDay = 60*hour + minute
 * (UT), 0 to 1439, which selects the stir.  The class then sends the 28
 * slots, 56 seconds, and stops.  The message is set by setMessage() at any
 * time and is used from the next startMinute().  The PTT and the 56 to 60
 * second ID or tuning tone are up to the INO.
 *
 * The character '*' in a message sends the tuning tone (375 Hz) in that
 * slot, as the DSP-10 does, in place of a character.
 *
 * Timing within the minute comes from counting audio samples, so the
 * slots are exactly 2 seconds at the class sample rate.  The audio starts
 * at the next 128 sample block after startMinute(), 2.7 ms at 48 kHz.
 *
 * This implementation was directed, specified and tested by W7PUA, with
 * the details crafted for the most part by Anthropic's Claude.  W7PUA
 * takes responsibility for any errors.
 */

#ifndef _radioPUA43modulator_f32_h
#define _radioPUA43modulator_f32_h

#include "Arduino.h"
#include "AudioStream_F32.h"
#include "radioPUA43Common.h"
#include <math.h>

class RadioPUA43Modulator_F32 : public AudioStream_F32 {
//GUI: inputs:0, outputs:1  //this line used for automatic generation of GUI node
//GUI: shortName: PUA43mod
public:
   RadioPUA43Modulator_F32(void) : AudioStream_F32(0, NULL) {
      setSampleRate_Hz(AUDIO_SAMPLE_RATE_EXACT);
      setMessage("");
      }

   RadioPUA43Modulator_F32(const AudioSettings_F32 &settings) : AudioStream_F32(0, NULL) {
      setSampleRate_Hz(settings.sample_rate_Hz);
      setMessage("");
      }

   // ----------------  Transmit control  ----------------

   // Start sending the message, at the top of a UT minute.  _minuteOfDay
   // is 60*hour + minute, UT, 0 to 1439.  Returns false, with no change, if
   // _minuteOfDay is out of range.  If a minute is already being sent, it
   // is stopped and the new one starts.
   bool startMinute(uint16_t _minuteOfDay);

   // True while the 56 seconds of the message are being sent
   bool busy(void)  { return transmitting; }

   // Stop now.  There is no ramp down.
   void cancelTransmit(void)  { transmitting = false; }

   // Slot being sent, 0 to 27, or -1 if idle.  The character position is
   // this, or (this mod 14) for a 14 character message.
   int16_t getSlotNumber(void)  { return transmitting ? (int16_t)slot : -1; }

   // ----------------  Message and mode  ----------------

   // The message, 14 or 28 characters.  Shorter messages are padded with
   // spaces, longer ones are cut off.  Lower case becomes upper case and
   // characters not in the PUA43 set become '?'.  '*' is the tuning tone.
   // Takes effect at the next startMinute().
   void setMessage(const char* _msg);
   // The message as it will be sent, after the conversions above
   const char* getMessage(void)  { return message; }

   // Spacing 'A', 'B' or 'C' (or 0 to 2).  Returns false, with no change, if
   // not valid.  Takes effect at the next startMinute().
   bool setSpacing(char _spacing);
   bool setSpacing(int _spacing);
   char getSpacingChar(void)  { return (char)('A' + spacing); }
   float32_t getToneSpacing_Hz(void)  { return pua43ToneSpacing_Hz(spacing); }

   // Message length, 14 or 28.  Returns false, with no change, if not
   // valid.  Takes effect at the next startMinute().
   bool setLength(uint8_t _length);
   uint8_t getLength(void)  { return length; }

   // Mode name, such as "PUA43-B28".  _s needs 10 characters.
   void getModeName(char* _s);

   // ----------------  Signal  ----------------

   // F0, the frequency of tone 0, Hz.  Default 450 Hz, as the PUA43
   // specification; change only by agreement with the other station.
   void setBaseFrequency(float32_t _f0)  { if(_f0 > 0.0f) baseHz = _f0; }
   float32_t getBaseFrequency(void)  { return baseHz; }

   // Frequency of the tone sent for '*', Hz.  Default 375 Hz (DSP-10).
   void setTuningFrequency(float32_t _f)  { if(_f > 0.0f) tuneHz = _f; }
   float32_t getTuningFrequency(void)  { return tuneHz; }

   // Zero-to-peak amplitude.  Default 1.0.  May be changed at any time.
   void amplitude(float32_t _a)  { magnitude = (_a < 0.0f) ? 0.0f : _a; }
   void setAmplitude(float32_t _a)  { amplitude(_a); }
   float32_t getAmplitude(void)  { return magnitude; }

   // Raised cosine rise and fall time of each 2 s tone, 1 to 10 ms.
   // Default 10 ms.  The tone is at full amplitude for 1.94 s or more.
   void setRampTime_ms(float32_t _ms);
   float32_t getRampTime_ms(void)  { return rampMs; }

   // Sample rate for this class only, normally set by AudioSettings_F32.
   // Any rate works.  Not changed while transmitting.
   void setSampleRate_Hz(const float32_t &_fs_Hz);

   // ----------------  Information  ----------------
   uint8_t getStir(void)  { return stirR; }         // R for the minute being sent
   // Tone number, 0 to 42, for slot _slot of the minute being sent, or -1
   // for the tuning tone '*'
   int16_t getTone(uint8_t _slot);
   // Frequency being sent now, Hz, or 0 if idle
   float32_t getFrequency(void)  { return transmitting ? toneHz : 0.0f; }
   void printInfo(void);

   virtual void update(void);

private:
   float32_t sampleRateHz = 48000.0f;
   float32_t baseHz = PUA43_BASE_HZ;
   float32_t tuneHz = PUA43_TUNE_HZ;
   float32_t magnitude = 1.0f;
   float32_t rampMs = 10.0f;
   uint8_t   spacing = PUA43_SPACING_A;
   uint8_t   length = 14;
   char      message[PUA43_MAX_LENGTH + 1];

   // Fixed for the minute being sent, set by startMinute()
   char      txMessage[PUA43_MAX_LENGTH + 1];
   uint8_t   txLength = 14;
   float32_t txSpacingHz = 9.375f;
   uint8_t   stirR = 0;

   volatile bool transmitting = false;
   uint8_t   slot = 0;                // 0 to 27
   uint32_t  slotSample = 0;          // Samples into the slot
   uint32_t  slotSamples = 96000;     // 2 s
   uint32_t  keySamples = 94080;      // Tone on, 1.96 s including ramps
   uint32_t  rampSamples = 480;
   float32_t toneHz = 0.0f;
   float32_t phase = 0.0f;            // 0 to 512
   float32_t dphi = 0.0f;

   void setSlotTone(void);
   void calcTiming(void);
};
#endif
