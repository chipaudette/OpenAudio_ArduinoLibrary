/*
 * radioQ65Modulator_F32.cpp
 *
 * License: MIT License. Use at your own risk. See radioQ65Modulator_F32.h
 *
 */

#include "radioQ65Modulator_F32.h"
// 513 values of the sine wave in a float array:
#include "sinTable512_f32.h"

// ---------------------------------------------------------------------------
// Q65 protocol constants, from WSJT-X lib/qra/q65
// ---------------------------------------------------------------------------

// Sync symbol positions, 1-based, per genq65.f90
static const uint8_t kQ65Sync[Q65_NUM_SYNC] = {
   1, 9,12,13,15,22,23,26,27,33,35,38,46,50,55,60,62,66,69,74,76,85 };

// GF(64) arithmetic, primitive polynomial x^6 + x + 1
static const uint8_t kGF64Log[64] = {
    0,  0,  1,  6,  2, 12,  7, 26,  3, 32, 13, 35,  8, 48, 27, 18,
    4, 24, 33, 16, 14, 52, 36, 54,  9, 45, 49, 38, 28, 41, 19, 56,
    5, 62, 25, 11, 34, 31, 17, 47, 15, 23, 53, 51, 37, 44, 55, 40,
   10, 61, 46, 30, 50, 22, 39, 43, 29, 60, 42, 21, 20, 59, 57, 58 }; // [0] unused
static const uint8_t kGF64Exp[63] = {
    1,  2,  4,  8, 16, 32,  3,  6, 12, 24, 48, 35,  5, 10, 20, 40,
   19, 38, 15, 30, 60, 59, 53, 41, 17, 34,  7, 14, 28, 56, 51, 37,
    9, 18, 36, 11, 22, 44, 27, 54, 47, 29, 58, 55, 45, 25, 50, 39,
   13, 26, 52, 43, 21, 42, 23, 46, 31, 62, 63, 61, 57, 49, 33 };

// Generator matrix of the (65,15) QRA code over GF(64), from
// q65_encoding_modules.f90.  Row j gives parity symbol j (0-49) as
// sum over i of message[i]*kQ65Gen[j][i].
static const uint8_t kQ65Gen[50][15] = {
   { 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 0 }, 
   { 0, 20, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 0 }, 
   { 0, 20, 0, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 0 }, 
   { 0, 20, 0, 1, 1, 0, 0, 0, 0, 0, 0, 0, 0, 1, 0 }, 
   { 0, 20, 0, 1, 1, 0, 0, 0, 10, 0, 0, 0, 0, 1, 0 }, 
   { 0, 20, 0, 1, 1, 0, 0, 0, 10, 0, 0, 0, 44, 1, 0 }, 
   { 0, 20, 0, 1, 1, 0, 0, 0, 10, 1, 0, 0, 44, 1, 0 }, 
   { 0, 20, 0, 1, 1, 0, 0, 0, 10, 1, 0, 0, 44, 1, 14 }, 
   { 0, 20, 0, 1, 1, 0, 0, 0, 10, 1, 31, 0, 44, 1, 14 }, 
   { 0, 20, 0, 1, 1, 33, 0, 0, 10, 1, 31, 0, 44, 1, 14 }, 
   { 56, 20, 0, 1, 1, 33, 0, 0, 10, 1, 31, 0, 44, 1, 14 }, 
   { 56, 20, 0, 1, 1, 33, 0, 1, 10, 1, 31, 0, 44, 1, 14 }, 
   { 56, 1, 0, 1, 1, 33, 0, 1, 10, 1, 31, 0, 44, 1, 14 }, 
   { 56, 1, 0, 1, 1, 33, 0, 1, 10, 1, 31, 36, 44, 1, 14 }, 
   { 56, 1, 0, 1, 1, 33, 0, 1, 43, 1, 31, 36, 44, 1, 14 }, 
   { 56, 1, 0, 1, 1, 33, 0, 1, 43, 17, 31, 36, 44, 1, 14 }, 
   { 56, 1, 0, 1, 1, 33, 0, 1, 43, 17, 31, 36, 36, 1, 14 }, 
   { 56, 1, 0, 1, 1, 33, 53, 1, 43, 17, 31, 36, 36, 1, 14 }, 
   { 56, 1, 0, 35, 1, 33, 53, 1, 43, 17, 31, 36, 36, 1, 14 }, 
   { 56, 1, 0, 35, 1, 33, 53, 1, 43, 17, 30, 36, 36, 1, 14 }, 
   { 56, 1, 0, 35, 1, 33, 53, 52, 43, 17, 30, 36, 36, 1, 14 }, 
   { 56, 1, 0, 35, 1, 32, 53, 52, 43, 17, 30, 36, 36, 1, 14 }, 
   { 56, 1, 60, 35, 1, 32, 53, 52, 43, 17, 30, 36, 36, 1, 14 }, 
   { 56, 1, 60, 35, 1, 32, 53, 52, 43, 17, 30, 36, 36, 49, 14 }, 
   { 56, 1, 60, 35, 1, 32, 53, 52, 43, 17, 30, 36, 37, 49, 14 }, 
   { 56, 1, 60, 35, 54, 32, 53, 52, 43, 17, 30, 36, 37, 49, 14 }, 
   { 56, 1, 60, 35, 54, 32, 53, 52, 1, 17, 30, 36, 37, 49, 14 }, 
   { 1, 1, 60, 35, 54, 32, 53, 52, 1, 17, 30, 36, 37, 49, 14 }, 
   { 1, 0, 60, 35, 54, 32, 53, 52, 1, 17, 30, 36, 37, 49, 14 }, 
   { 1, 0, 60, 35, 54, 32, 53, 52, 1, 17, 30, 37, 37, 49, 14 }, 
   { 1, 0, 61, 35, 54, 32, 53, 52, 1, 17, 30, 37, 37, 49, 14 }, 
   { 1, 0, 61, 35, 54, 32, 53, 52, 1, 48, 30, 37, 37, 49, 14 }, 
   { 1, 0, 61, 35, 54, 32, 53, 52, 1, 48, 30, 37, 37, 49, 15 }, 
   { 1, 0, 61, 35, 54, 0, 53, 52, 1, 48, 30, 37, 37, 49, 15 }, 
   { 1, 0, 61, 35, 54, 0, 52, 52, 1, 48, 30, 37, 37, 49, 15 }, 
   { 1, 0, 61, 35, 54, 0, 52, 52, 1, 48, 30, 37, 37, 0, 15 }, 
   { 1, 0, 61, 35, 54, 0, 52, 34, 1, 48, 30, 37, 37, 0, 15 }, 
   { 1, 0, 61, 35, 54, 0, 52, 34, 1, 48, 30, 37, 0, 0, 15 }, 
   { 1, 0, 61, 35, 54, 0, 52, 34, 1, 48, 30, 20, 0, 0, 15 }, 
   { 1, 0, 0, 35, 54, 0, 52, 34, 1, 48, 30, 20, 0, 0, 15 }, 
   { 1, 0, 0, 35, 54, 0, 52, 34, 1, 0, 30, 20, 0, 0, 15 }, 
   { 0, 0, 0, 35, 54, 0, 52, 34, 1, 0, 30, 20, 0, 0, 15 }, 
   { 0, 0, 0, 35, 54, 0, 52, 34, 1, 0, 38, 20, 0, 0, 15 }, 
   { 0, 0, 0, 35, 0, 0, 52, 34, 1, 0, 38, 20, 0, 0, 15 }, 
   { 0, 0, 0, 35, 0, 0, 52, 0, 1, 0, 38, 20, 0, 0, 15 }, 
   { 0, 0, 0, 35, 0, 0, 52, 0, 1, 0, 38, 20, 0, 0, 0 }, 
   { 0, 0, 0, 35, 0, 0, 52, 0, 0, 0, 38, 20, 0, 0, 0 }, 
   { 0, 0, 0, 35, 0, 0, 52, 0, 0, 0, 38, 0, 0, 0, 0 }, 
   { 0, 0, 0, 0, 0, 0, 52, 0, 0, 0, 38, 0, 0, 0, 0 }, 
   { 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 38, 0, 0, 0, 0 }
};

#define Q65_CRC12_POLY 0xF01   // From q65.c, MSB=a0 LSB=a11

// ---------------------------------------------------------------------------
// Transmit control
// ---------------------------------------------------------------------------

bool RadioQ65Modulator_F32::sendData(const char* _data, int16_t _specialCase) {
   if(q65Transmit)          // Busy transmitting
      return false;
   if(_specialCase != 2)
      {
      if(_data == NULL)
         return false;
      // Q65 packing wants upper case and at most 37 characters
      char msg[38];
      int n = 0;
      while(_data[n] != 0 && n < 37)
         {
         char c = _data[n];
         if(c >= 'a' && c <= 'z') c -= ('a' - 'A');
         msg[n++] = c;
         }
      msg[n] = 0;
      pack77(msg, packedPayload);       // Build the 77-bit payload
      genq65(packedPayload, tones);     // 85 channel tones
      }
   if(_specialCase != 1)
      {
      symbolCount = 0;
      sampleSent = 0;
      nextSymbolStart = symbolStartSample(1);
      totalSamples = symbolStartSample(Q65_NUM_SYMBOLS);
      currentPhase = 0.0f;
      setSymbolFrequency();
      q65Transmit = true;               // update() starts at next block
      }
   return true;
   }

void RadioQ65Modulator_F32::update(void) {
   audio_block_f32_t *blockOut;
   uint16_t index;
   float32_t a, b, mag;

   if(!q65Transmit)
      return;
   blockOut = AudioStream_F32::allocate_f32();
   if (!blockOut)
      return;

   int nBlock = blockOut->length;
   for(int kk=0; kk<nBlock; kk++)
      {
      if(!q65Transmit)                  // Finished in this block, pad with zeros
         {
         blockOut->data[kk] = 0.0f;
         continue;
         }
      if(sampleSent >= nextSymbolStart)    // Start of a new symbol
         {
         symbolCount++;
         nextSymbolStart = symbolStartSample(symbolCount + 1);
         }
      setSymbolFrequency();  // Each sample, so frequency changes apply promptly

      // Raised cosine ramps at start and end
      mag = magnitude;
      if(sampleSent < rampSamples)
         mag *= 0.5f*(1.0f - cosf(PI*(float32_t)sampleSent/(float32_t)rampSamples));
      else if((totalSamples - sampleSent) <= rampSamples)
         mag *= 0.5f*(1.0f - cosf(PI*(float32_t)(totalSamples - sampleSent - 1)/(float32_t)rampSamples));

      // Phase continuous oscillator, 512 phase units per cycle
      index = (uint16_t)currentPhase;
      float32_t deltaPhase = currentPhase - (float32_t)index;
      a = sinTable512_f32[index];
      b = sinTable512_f32[index+1];
      blockOut->data[kk] = mag*(a + (b - a)*deltaPhase);  // Linear interpolation

      currentPhase += dphi;
      while(currentPhase >= 512.0f)
         currentPhase -= 512.0f;

      if(++sampleSent >= totalSamples)    // End of transmission
         {
         q65Transmit = false;
         symbolCount = 0;
         }
      }
   AudioStream_F32::transmit(blockOut);
   AudioStream_F32::release(blockOut);
   }

void RadioQ65Modulator_F32::printQ65TransmitInfo(void) {
   char name[12];
   getModeName(name);
   Serial.println(q65Transmit ? "Q65 in Transmission" : "Q65 Transmit Idle");
   Serial.print("Mode                 = "); Serial.println(name);
   Serial.print("Sample Rate, Hz      = "); Serial.println(sampleRateHz);
   Serial.print("Sync Frequency, Hz   = "); Serial.println(freqSync);
   Serial.print("Tone Spacing, Hz     = "); Serial.println(getToneSpacing_Hz(), 4);
   Serial.print("Bandwidth, Hz        = "); Serial.println(getBandwidth_Hz(), 2);
   Serial.print("Symbol Time, s       = "); Serial.println(getSymbolTime_s(), 4);
   Serial.print("Tx Duration, s       = "); Serial.println(getTxDuration_s(), 3);
   Serial.print("Tx Delay, ms         = "); Serial.println(getTxDelay_ms());
   Serial.print("Ramp Samples         = "); Serial.println(rampSamples);
   Serial.print("Current Symbol       = "); Serial.println(symbolCount);
   Serial.print("Current Tone         = "); Serial.println((int)tones[symbolCount]);
   Serial.print("Samples Sent         = "); Serial.println(sampleSent);
   Serial.print("Total Samples        = "); Serial.println(totalSamples);
   Serial.println("");
   }

// ---------------------------------------------------------------------------
// Q65 encoding: 77-bit payload -> 85 channel tones
// ---------------------------------------------------------------------------

uint8_t RadioQ65Modulator_F32::gf64Mult(uint8_t a, uint8_t b) {
   if(a == 0 || b == 0) return 0;
   return kGF64Exp[(kGF64Log[a] + kGF64Log[b]) % 63];
   }

// CRC-12 over sz 6-bit symbols, processed LSB first (q65.c _q65_crc12).
// Result is 2 symbols, y[0] low 6 bits, y[1] high 6 bits.
void RadioQ65Modulator_F32::q65Crc12(const uint8_t *x, int sz, uint8_t *y) {
   uint16_t sr = 0;
   for(int k=0; k<sz; k++)
      {
      uint8_t t = x[k];
      for(int j=0; j<6; j++)
         {
         if((t ^ sr) & 0x01)
            sr = (sr >> 1) ^ Q65_CRC12_POLY;
         else
            sr = (sr >> 1);
         t >>= 1;
         }
      }
   y[0] = sr & 0x3F;
   y[1] = (sr >> 6) & 0x3F;
   }

// [IN]  payload - 10 bytes, 77-bit payload, MSB first
// [OUT] itone   - 85 tones, 0 (sync) to 64
void RadioQ65Modulator_F32::genq65(const uint8_t *payload, uint8_t *itone) {
   uint8_t msg[15];     // 13 message symbols + 2 CRC symbols

   // WSJT-X: RR73 packed as grid "RR73" (32373) becomes the RR73 token
   // (32403).  The ft8_lib packgrid() already gives 32403; this is here for
   // tones coming from other packers.
   uint8_t p[10];
   memcpy(p, payload, 10);
   p[9] &= 0xF8;                       // Clear bits 78-80
   uint8_t i3 = (p[9] >> 3) & 0x07;   // Bits 75-77 (1-based)
   uint32_t g15 = 0;                   // Bits 60-74 (1-based)
   for(int b=0; b<15; b++)
      {
      int bit = 59 + b;                // 0-based
      g15 = (g15 << 1) | ((p[bit/8] >> (7 - bit % 8)) & 1);
      }
   if(i3 == 1 && g15 == 32373)
      {
      uint32_t v = 32403;              // '111111010010011'
      // Replace bits 60-74 (1-based) = byte bits 59-73 (0-based)
      for(int b=0; b<15; b++)
         {
         int bit = 59 + b;
         uint8_t m = 0x80 >> (bit % 8);
         if(v & (1 << (14 - b)))  p[bit/8] |= m;
         else                     p[bit/8] &= ~m;
         }
      }

   // 77 bits plus one zero bit = 78 bits = 13 six-bit symbols, MSB first
   for(int s=0; s<13; s++)
      {
      uint8_t v = 0;
      for(int b=0; b<6; b++)
         {
         int bit = 6*s + b;
         v <<= 1;
         if(bit < 77 && (p[bit/8] & (0x80 >> (bit % 8))))
            v |= 1;
         }
      msg[s] = v;
      }
   q65Crc12(msg, 13, &msg[13]);

   // Systematic symbols 0-12 sent; CRC symbols 13, 14 punctured
   for(int i=0; i<13; i++)
      codeword63[i] = msg[i];
   for(int j=0; j<50; j++)
      {
      uint8_t c = 0;
      for(int i=0; i<15; i++)
         c ^= gf64Mult(msg[i], kQ65Gen[j][i]);
      codeword63[13 + j] = c;
      }

   // Insert sync symbols, tone 0.  Data symbol d is sent as tone d+1.
   int js = 0, k = 0;
   for(int i=1; i<=Q65_NUM_SYMBOLS; i++)
      {
      if(js < Q65_NUM_SYNC && i == kQ65Sync[js])
         {
         itone[i-1] = 0;
         js++;
         }
      else
         itone[i-1] = codeword63[k++] + 1;
      }
   }

// ---------------------------------------------------------------------------
// 77-bit message packing, from radioFT8Modulator_F32.h, which is
// from Karlis Goba's https://github.com/kgoba/ft8_lib
// MIT license, Copyright (c) 2018 Karlis Goba
// ---------------------------------------------------------------------------

static const char A0s[43] = " 0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZ+-./?";
static const char A1s[38] = " 0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZ";
static const char A2s[37] = "0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZ";
static const char A3s[11] = "0123456789";
static const char A4s[28] = " ABCDEFGHIJKLMNOPQRSTUVWXYZ";

   // Pack a special token, a 22-bit hash code, or a valid base call
   // into a 28-bit integer.
int32_t RadioQ65Modulator_F32::pack28(const char *callsign) {
      int32_t NTOKENS = 2063592L;
      int32_t MAX22   = 4194304L;

      // Check for special tokens first
      if (starts_with(callsign, "DE "))   return 0;
      if (starts_with(callsign, "QRZ "))  return 1;
      if (starts_with(callsign, "CQ "))   return 2;

      if (starts_with(callsign, "CQ_"))
         {
         //int nnum = 0, nlet = 0;
         // TODO:
         // if(nnum.eq.3 .and. nlet.eq.0) then n28=3+nqsy
         // if(nlet.ge.1 .and. nlet.le.4 .and. nnum.eq.0) then n28=3+1000+m
         }

      // TODO: Check for <...> callsign
      // if(text(1:1).eq.'<')then
      //   call save_hash_call(text,n10,n12,n22)   !Save callsign in hash table
      //   n28=NTOKENS + n22
      char c6[6] = {' ', ' ', ' ', ' ', ' ', ' '};

      int length = 0; // strlen(callsign);  // We will need it later
      while (callsign[length] != ' ' && callsign[length] != 0)
         {
         length++;
         }
      // Copy callsign to 6 character buffer
      if (starts_with(callsign, "3DA0") && length <= 7)
         {
         // Work-around for Swaziland prefix: 3DA0XYZ -> 3D0XYZ
         memcpy(c6, "3D0", 3);
         memcpy(c6 + 3, callsign + 4, length - 4);
         }
      else if (starts_with(callsign, "3X") && is_letter(callsign[2]) && length <= 7)
         {
         // Work-around for Guinea prefixes: 3XA0XYZ -> QA0XYZ
         memcpy(c6, "Q", 1);
         memcpy(c6 + 1, callsign + 2, length - 2);
         }
      else
         {
         if (is_digit(callsign[2]) && length <= 6)
            {
            // AB0XYZ
            memcpy(c6, callsign, length);
            }
         else if (is_digit(callsign[1]) && length <= 5)
            {
            // A0XYZ -> " A0XYZ"
            memcpy(c6 + 1, callsign, length);
            }
         }
      // Check for standard callsign
      int i0, i1, i2, i3, i4, i5;
      if((i0 = char_index(A1s, c6[0])) >= 0 && (i1 = char_index(A2s, c6[1])) >= 0 &&
         (i2 = char_index(A3s, c6[2])) >= 0 && (i3 = char_index(A4s, c6[3])) >= 0 &&
         (i4 = char_index(A4s, c6[4])) >= 0 && (i5 = char_index(A4s, c6[5])) >= 0)
         {
         //printf("Pack28: idx=[%d, %d, %d, %d, %d, %d]\n", i0, i1, i2, i3, i4, i5);
         // This is a standard callsign
         int32_t n28 = i0;
         n28 = n28 * 36 + i1;
         n28 = n28 * 10 + i2;
         n28 = n28 * 27 + i3;
         n28 = n28 * 27 + i4;
         n28 = n28 * 27 + i5;
         //printf("Pack28: n28=%d (%04xh)\n", n28, n28);
         return NTOKENS + MAX22 + n28;
         }
      //char text[13];
      //if (length > 13) return -1;

      // TODO:
      // Treat this as a nonstandard callsign: compute its 22-bit hash
      // call save_hash_call(text,n10,n12,n22)   !Save callsign in hash table
      // n28=NTOKENS + n22
      // n28=iand(n28,ishft(1,28)-1)
      return -1;
   }      // End pack28()

uint16_t RadioQ65Modulator_F32::packgrid(const char *grid4) {
    //constexpr uint16_t MAXGRID4 = 32400;
    uint16_t MAXGRID4 = 32400;

    if (grid4 == 0) {
        // Two callsigns only, no report/grid
        return MAXGRID4 + 1;
    }

    // Take care of special cases
    if (equals(grid4, "RRR")) return MAXGRID4 + 2;
    if (equals(grid4, "RR73")) return MAXGRID4 + 3;
    if (equals(grid4, "73")) return MAXGRID4 + 4;

    // Check for standard 4 letter grid
    if (in_range(grid4[0], 'A', 'R') &&
        in_range(grid4[1], 'A', 'R') &&
        is_digit(grid4[2]) && is_digit(grid4[3]))
    {
        //if (w(3).eq.'R ') ir=1
        uint16_t igrid4 = (grid4[0] - 'A');
        igrid4 = igrid4 * 18 + (grid4[1] - 'A');
        igrid4 = igrid4 * 10 + (grid4[2] - '0');
        igrid4 = igrid4 * 10 + (grid4[3] - '0');
        return igrid4;
    }

    // Parse report: +dd / -dd / R+dd / R-dd
    // TODO: check the range of dd
    if (grid4[0] == 'R') {
        int dd = dd_to_int(grid4 + 1, 3);
        uint16_t irpt = 35 + dd;
        return (MAXGRID4 + irpt) | 0x8000;  // ir = 1
    }
    else {
        int dd = dd_to_int(grid4, 3);
        uint16_t irpt = 35 + dd;
        return (MAXGRID4 + irpt);           // ir = 0
    }

    return MAXGRID4 + 1;
   }

// Pack Type 1 (Standard 77-bit message) and Type 2 (ditto, with a "/P" call)
int RadioQ65Modulator_F32::pack77_1(const char *msg, uint8_t *b77) {
    // Locate the first delimiter
    const char *s1 = strchr(msg, ' ');
    if (s1 == 0) return -1;

    const char *call1 = msg;        // 1st call
    const char *call2 = s1 + 1;     // 2nd call

    int32_t n28a = pack28(call1);
    int32_t n28b = pack28(call2);

    if (n28a < 0 || n28b < 0) return -1;

    uint16_t igrid4;

    // Locate the second delimiter
    const char *s2 = strchr(s1 + 1, ' ');
    if (s2 != 0) {
        igrid4 = packgrid(s2 + 1);
    }
    else {
        // Two callsigns, no grid/report
        igrid4 = packgrid(0);
    }

    uint8_t i3 = 1; // No suffix or /R

    // TODO: check for suffixes
    // if(char_index(w(1),'/P').ge.4 .or. char_index(w(2),'/P').ge.4) i3=2  !Type 2, with "/P"
    // if(char_index(w(1),'/P').ge.4 .or. char_index(w(1),'/R').ge.4) ipa=1
    // if(char_index(w(2),'/P').ge.4 .or. char_index(w(2),'/R').ge.4) ipb=1

    // Shift in ipa and ipb bits into n28a and n28b
    n28a <<= 1; // ipa = 0
    n28b <<= 1; // ipb = 0

    // Pack into (28 + 1) + (28 + 1) + (1 + 15) + 3 bits
    // write(c77,1000) n28a,ipa,n28b,ipb,ir,igrid4,i3
    // 1000 format(2(b28.28,b1),b1,b15.15,b3.3)

    b77[0] = (n28a >> 21);
    b77[1] = (n28a >> 13);
    b77[2] = (n28a >> 5);
    b77[3] = (uint8_t)(n28a << 3) | (uint8_t)(n28b >> 26);
    b77[4] = (n28b >> 18);
    b77[5] = (n28b >> 10);
    b77[6] = (n28b >> 2);
    b77[7] = (uint8_t)(n28b << 6) | (uint8_t)(igrid4 >> 10);
    b77[8] = (igrid4 >> 2);
    b77[9] = (uint8_t)(igrid4 << 6) | (uint8_t)(i3 << 3);

    return 0;
   }

void RadioQ65Modulator_F32::packtext77(const char *text, uint8_t *b77) {
    int length = strlen(text);

    // Skip leading and trailing spaces
    while (*text == ' ' && *text != 0) {
        ++text;
        --length;
    }
    while (length > 0 && text[length - 1] == ' ') {
        --length;
    }

    // Clear the first 72 bits representing a long number
    for (int i = 0; i < 9; ++i) {
        b77[i] = 0;
    }

    // Now express the text as base-42 number stored
    // in the first 72 bits of b77
    for (int j = 0; j < 13; ++j) {
        // Multiply the long integer in b77 by 42
        uint16_t x = 0;
        for (int i = 8; i >= 0; --i) {
            x += b77[i] * (uint16_t)42;
            b77[i] = (x & 0xFF);
            x >>= 8;
        }

        // Get the index of the current char
        if (j < length) {
            int q = char_index(A0s, text[j]);
            x = (q > 0) ? q : 0;
        }
        else {
            x = 0;
        }
        // Here we double each added number in order to have the result multiplied
        // by two as well, so that it's a 71 bit number left-aligned in 72 bits (9 bytes)
        x <<= 1;

        // Now add the number to our long number
        for (int i = 8; i >= 0; --i) {
            if (x == 0) break;
            x += b77[i];
            b77[i] = (x & 0xFF);
            x >>= 8;
        }
    }

    // Set n3=0 (bits 71..73) and i3=0 (bits 74..76)
    b77[8] &= 0xFE;
    b77[9] &= 0x00;
   }

// pack77()
// [IN] msg - 10 byte array consisting of 77 bit payload (MSB first)
// [OUT] payload - 10 byte array consisting of 77 bit payload (MSB first)
int RadioQ65Modulator_F32::pack77(const char *msg, uint8_t *c77) {
    // Check Type 1 (Standard 77-bit message) or Type 2, with optional "/P"
    if (0 == pack77_1(msg, c77))
        {
        return 0;
        }

    // TODO:
    // Check 0.5 (telemetry)
    // i3=0 n3=5 write(c77,1006) ntel,n3,i3 1006 format(b23.23,2b24.24,2b3.3)

    // Check Type 4 (One nonstandard call and one hashed call)
    // pack77_4(nwords,w,i3,n3,c77)

    // Default to free text
    // i3=0 n3=0
    packtext77(msg, c77);
    return 0;
   }

bool RadioQ65Modulator_F32::starts_with(const char *string, const char *prefix) {
    return 0 == memcmp(string, prefix, strlen(prefix));
   }

bool RadioQ65Modulator_F32::is_digit(char c) {
    return (c >= '0') && (c <= '9');
   }

bool RadioQ65Modulator_F32::is_letter(char c) {
    return ((c >= 'A') && (c <= 'Z')) || ((c >= 'a') && (c <= 'z'));
   }

bool RadioQ65Modulator_F32::in_range(char c, char min, char max) {
    return (c >= min) && (c <= max);
   }

bool RadioQ65Modulator_F32::equals(const char *string1, const char *string2) {
    return 0 == strcmp(string1, string2);
   }

int RadioQ65Modulator_F32::char_index(const char *string, char c) {
    for (int i = 0; *string; ++i, ++string) {
        if (c == *string) {
            return i;
        }
    }
    return -1;  // Not found
   }

// Parse a 2 digit integer from string
int RadioQ65Modulator_F32::dd_to_int(const char *str, int length) {
    int result = 0;
    bool negative;
    int i;
    if (str[0] == '-') {
        negative = true;
        i = 1;                          // Consume the - sign
    }
    else {
        negative = false;
        i = (str[0] == '+') ? 1 : 0;    // Consume a + sign if found
    }
    while (i < length) {
        if (str[i] == 0) break;
        if (!is_digit(str[i])) break;
        result *= 10;
        result += (str[i] - '0');
        ++i;
    }
    return negative ? -result : result;
}
