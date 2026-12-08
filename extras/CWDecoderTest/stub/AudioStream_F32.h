// AudioStream_F32.h  PC stand-in.  The harness hands a block to a decoder
// with feed(), which calls the decoder's own update(), as the Teensy audio
// interrupt would.
#pragma once
#include "Arduino.h"
#include "arm_math.h"
#define AUDIO_SAMPLE_RATE_EXACT 44100.0f
struct audio_block_f32_t { float32_t data[128]; int length = 128; };
struct AudioSettings_F32 { float sample_rate_Hz; int audio_block_samples;
   AudioSettings_F32(float f, int n): sample_rate_Hz(f), audio_block_samples(n) {} };
class AudioStream_F32 {
public:
   AudioStream_F32(int, audio_block_f32_t**) {}
   virtual ~AudioStream_F32() {}
   void feed(audio_block_f32_t* b)  { inBlock = b;  update();  inBlock = nullptr; }
   audio_block_f32_t* receiveReadOnly_f32(int = 0)  { audio_block_f32_t* b = inBlock;  inBlock = nullptr;  return b; }
   audio_block_f32_t* receiveWritable_f32(int = 0)  { return receiveReadOnly_f32(); }
   static audio_block_f32_t* allocate_f32()  { static audio_block_f32_t b;  return &b; }
   void transmit(audio_block_f32_t*, int = 0)  {}
   static void release(audio_block_f32_t*)  {}
   virtual void update(void) = 0;
private:
   audio_block_f32_t* inBlock = nullptr;
   };
