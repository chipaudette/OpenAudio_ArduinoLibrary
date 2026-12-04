/*
 * radioPUA43Modulator_F32.cpp
 *
 * PUA43 transmit modulator.  See radioPUA43Modulator_F32.h.
 *
 * MIT License.  Copyright (c) 2026 Bob Larkin.  See radioPUA43Modulator_F32.h.
 */

#include "radioPUA43Modulator_F32.h"
#include "sinTable512_f32.h"

void RadioPUA43Modulator_F32::setSampleRate_Hz(const float32_t &_fs_Hz) {
   if(transmitting || _fs_Hz < 8000.0f)
      return;
   sampleRateHz = _fs_Hz;
   calcTiming();
   }

void RadioPUA43Modulator_F32::setRampTime_ms(float32_t _ms) {
   if(transmitting)
      return;
   if(_ms < 1.0f)   _ms = 1.0f;
   if(_ms > 10.0f)  _ms = 10.0f;
   rampMs = _ms;
   calcTiming();
   }

void RadioPUA43Modulator_F32::calcTiming(void) {
   slotSamples = (uint32_t)(0.5f + (float32_t)PUA43_SLOT_SEC*sampleRateHz);
   keySamples  = (uint32_t)(0.5f + 1.96f*sampleRateHz);    // On, including ramps
   rampSamples = (uint32_t)(0.5f + 0.001f*rampMs*sampleRateHz);
   if(rampSamples < 1)
      rampSamples = 1;
   }

void RadioPUA43Modulator_F32::setMessage(const char* _msg) {
   int i = 0;
   if(_msg)
      {
      for( ; i<PUA43_MAX_LENGTH && _msg[i] != 0; i++)
         {
         char c = _msg[i];
         if(c == PUA43_TUNE_CHAR)
            message[i] = c;
         else
            message[i] = pua43SymbolToChar(pua43CharToSymbol(c));
         }
      }
   for( ; i<PUA43_MAX_LENGTH; i++)
      message[i] = ' ';
   message[PUA43_MAX_LENGTH] = 0;
   }

bool RadioPUA43Modulator_F32::setSpacing(char _spacing) {
   if(_spacing >= 'a' && _spacing <= 'c')
      _spacing -= 32;
   if(_spacing < 'A' || _spacing > 'C')
      return false;
   spacing = (uint8_t)(_spacing - 'A');
   return true;
   }

bool RadioPUA43Modulator_F32::setSpacing(int _spacing) {
   if(_spacing >= 'A')                  // A char passed as an int
      return setSpacing((char)_spacing);
   if(_spacing < 0 || _spacing > 2)
      return false;
   spacing = (uint8_t)_spacing;
   return true;
   }

bool RadioPUA43Modulator_F32::setLength(uint8_t _length) {
   if(_length != 14 && _length != 28)
      return false;
   length = _length;
   return true;
   }

void RadioPUA43Modulator_F32::getModeName(char* _s) {
   sprintf(_s, "PUA43-%c%d", (char)('A' + spacing), length);
   }

bool RadioPUA43Modulator_F32::startMinute(uint16_t _minuteOfDay) {
   if(_minuteOfDay >= PUA43_STIR_SIZE)
      return false;
   __disable_irq();
   memcpy(txMessage, message, PUA43_MAX_LENGTH + 1);
   txLength = length;
   txSpacingHz = pua43ToneSpacing_Hz(spacing);
   stirR = pua43Stir[_minuteOfDay];
   slot = 0;
   slotSample = 0;
   setSlotTone();
   phase = 0.0f;
   transmitting = true;
   __enable_irq();
   return true;
   }

int16_t RadioPUA43Modulator_F32::getTone(uint8_t _slot) {
   if(_slot >= PUA43_MSG_SLOTS)
      return -1;
   char c = txMessage[(txLength == 14) ? (_slot % 14) : _slot];
   if(c == PUA43_TUNE_CHAR)
      return -1;
   return (int16_t)pua43Tone(pua43CharToSymbol(c), stirR);
   }

// Frequency for the current slot
void RadioPUA43Modulator_F32::setSlotTone(void) {
   int16_t k = getTone(slot);
   if(k < 0)
      toneHz = tuneHz;
   else
      toneHz = baseHz + txSpacingHz*(float32_t)k;
   dphi = 512.0f*toneHz/sampleRateHz;
   }

void RadioPUA43Modulator_F32::update(void) {
   audio_block_f32_t *blockOut;

   if(!transmitting)
      return;
   blockOut = AudioStream_F32::allocate_f32();
   if(!blockOut)
      return;

   for(int kk=0; kk<blockOut->length; kk++)
      {
      if(!transmitting)                  // Finished in this block
         {
         blockOut->data[kk] = 0.0f;
         continue;
         }
      float32_t y = 0.0f;
      if(slotSample < keySamples)         // Key down part of the slot
         {
         float32_t mag = magnitude;
         if(slotSample < rampSamples)
            mag *= 0.5f*(1.0f - cosf(PI*(float32_t)slotSample/(float32_t)rampSamples));
         else if(keySamples - slotSample <= rampSamples)
            mag *= 0.5f*(1.0f - cosf(PI*(float32_t)(keySamples - slotSample - 1)/(float32_t)rampSamples));
         uint16_t index = (uint16_t)phase;
         float32_t delta = phase - (float32_t)index;
         float32_t a = sinTable512_f32[index];
         float32_t b = sinTable512_f32[index+1];
         y = mag*(a + (b - a)*delta);
         phase += dphi;
         if(phase >= 512.0f)
            phase -= 512.0f;
         }
      blockOut->data[kk] = y;

      if(++slotSample >= slotSamples)     // Next slot
         {
         slotSample = 0;
         if(++slot >= PUA43_MSG_SLOTS)    // 56 seconds done
            transmitting = false;
         else
            {
            setSlotTone();
            phase = 0.0f;                 // Tone starts from 0 after the key-up gap
            }
         }
      }
   AudioStream_F32::transmit(blockOut);
   AudioStream_F32::release(blockOut);
   }

void RadioPUA43Modulator_F32::printInfo(void) {
   char name[12];
   getModeName(name);
   Serial.println(transmitting ? "PUA43 in transmission" : "PUA43 transmit idle");
   Serial.print("Mode (next minute)   = "); Serial.println(name);
   Serial.print("Message (next)       = |"); Serial.print(message);  Serial.println("|");
   Serial.print("Sample rate, Hz      = "); Serial.println(sampleRateHz);
   Serial.print("Base F0, Hz          = "); Serial.println(baseHz, 3);
   Serial.print("Tone spacing, Hz     = "); Serial.println(getToneSpacing_Hz(), 3);
   Serial.print("Tuning tone, Hz      = "); Serial.println(tuneHz, 1);
   Serial.print("Amplitude            = "); Serial.println(magnitude, 5);
   Serial.print("Ramp, ms             = "); Serial.println(rampMs, 1);
   if(transmitting)
      {
      Serial.print("Stir R               = "); Serial.println(stirR);
      Serial.print("Slot                 = "); Serial.println(slot);
      Serial.print("Frequency now, Hz    = "); Serial.println(toneHz, 3);
      }
   }
