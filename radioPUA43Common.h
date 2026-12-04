/*
 * radioPUA43Common.h
 *
 * Definitions shared by RadioPUA43Modulator_F32 and
 * RadioPUA43Demodulator_F32: the PUA43 character set, the stir table and
 * the mode constants.  See radioPUA43Modulator_F32.h for the description
 * of the PUA43 mode.
 *
 * MIT License.  Copyright (c) 2026 Bob Larkin.  See radioPUA43Modulator_F32.h.
 */

#ifndef _radioPUA43common_h
#define _radioPUA43common_h

#include "Arduino.h"
#include "arm_math.h"     // float32_t

#define PUA43_NUM_SYMBOLS     43       // Symbols (and tones), S = 0 to 42
#define PUA43_MAX_LENGTH      28       // Message positions, 14 or 28
#define PUA43_STIR_SIZE     1440       // One stir value per minute of the UT day
#define PUA43_SLOT_SEC         2       // Each position is sent in a 2 second slot
#define PUA43_MSG_SLOTS       28       // Slots per minute, 0 to 56 seconds
#define PUA43_BASE_HZ      450.0f      // F0, the frequency of tone 0
#define PUA43_TUNE_HZ      375.0f      // Tuning tone and ID frequency, DSP-10 v3.14+
#define PUA43_TUNE_CHAR       '*'      // Sends the tuning tone in a message slot

// Spacing, the first parameter of the mode name PUA43-A14 etc.
#define PUA43_SPACING_A        0       //  9.375 Hz
#define PUA43_SPACING_B        1       // 18.75 Hz
#define PUA43_SPACING_C        2       // 37.5 Hz

// The stir, R, for each minute of the UT day.  In radioPUA43Stir.cpp.
extern const uint8_t pua43Stir[PUA43_STIR_SIZE];

// Tone spacing, Hz, for PUA43_SPACING_A to _C
static inline float32_t pua43ToneSpacing_Hz(uint8_t _spacing) {
   return 9.375f*(float32_t)(1 << (_spacing > 2 ? 2 : _spacing));
   }

// ASCII character to PUA43 symbol S, 0 to 42.  Lower case is the same as
// upper case.  Characters that are not in the set are sent as '?' (S=15),
// as the DSP-10 does.  The tuning character '*' is not a symbol; check for
// it before calling this.
static inline uint8_t pua43CharToSymbol(char _c) {
   if(_c >= '0' && _c <= '9')  return (uint8_t)(_c - '0');
   if(_c >= 'A' && _c <= 'Z')  return (uint8_t)(_c - 'A' + 17);
   if(_c >= 'a' && _c <= 'z')  return (uint8_t)(_c - 'a' + 17);
   switch(_c)
      {
      case '.':  return 10;
      case ',':  return 11;
      case ' ':  return 12;
      case '/':  return 13;
      case '#':  return 14;      // "Previous message received"
      case '?':  return 15;
      case '$':  return 16;      // Shift, undefined at this time
      default:   return 15;      // '?'
      }
   }

// PUA43 symbol S, 0 to 42, to its ASCII character
static inline char pua43SymbolToChar(uint8_t _s) {
   static const char tbl[] = "0123456789., /#?$ABCDEFGHIJKLMNOPQRSTUVWXYZ";
   return (_s < PUA43_NUM_SYMBOLS) ? tbl[_s] : '?';
   }

// The tone number, 0 to 42, sent for symbol S in a minute with stir R.
// Tone k is at F0 + k*spacing.  This follows the DSP-10 UHFA program,
// k = mod43(S - R), so that a DSP-10 can receive it.  (The written
// specification, PUA43_1.TXT, shows mod43(R + S); the UHFA code is what
// is on the air.)
static inline uint8_t pua43Tone(uint8_t sym, uint8_t stir) {
   int k = (int)sym - (int)stir;
   if(k < 0)  k += PUA43_NUM_SYMBOLS;
   return (uint8_t)k;
   }

// The symbol S for a received tone number k, with stir R.  Inverse of
// pua43Tone().
static inline uint8_t pua43Symbol(uint8_t tone, uint8_t stir) {
   int s = (int)tone + (int)stir;
   if(s >= PUA43_NUM_SYMBOLS)  s -= PUA43_NUM_SYMBOLS;
   return (uint8_t)s;
   }

#endif
