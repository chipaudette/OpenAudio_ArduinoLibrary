/*
 * PUA43Transmit.ino
 *
 * Transmits the PUA43 weak signal mode of the DSP-10, using
 * RadioPUA43Modulator_F32 for the message and radioCWModulator_F32 for the
 * 56 to 60 second ID and tuning tone.  Output is on both I2S channels
 * (Teensy Audio Adaptor, SGTL5000).  Teensy 4.x.
 * This INO is in the public domain.
 *
 * PUA43 is for two stations that have agreed on time, frequency and
 * mode beforehand.  One transmits in even UT minutes and the other in odd
 * minutes.  Each transmit minute:
 *     0 to 56 s     The message, 14 or 28 characters, 2 s each
 *    56 to 59.7 s   A 375 Hz tone for tuning, or every 5 minutes the
 *                   Morse ID at 375 Hz, 25 wpm, as the DSP-10 does
 *
 * TIME.  PUA43 needs UT to about 30 ms, and the minute of the day sets
 * the frequency stir, so the clock must be right, not just in step.
 * This INO uses the Teensy RTC (battery backed on a T4.x with a coin
 * cell).  Teensyduino sets the RTC to the PC's LOCAL time at upload, so
 * either set UTC_OFFSET_HOURS below, or set UT with the T command.  The
 * + and - commands then trim the clock in 0.1 s steps, for example by
 * watching a GPS or WWV tick, or by checking that the other station's
 * receiver shows the best result.  The RTC is read to the millisecond by
 * catching the change of its seconds count.  For a permanent station,
 * replace getUT_ms() with GPS 1 PPS timing.
 *
 * Serial commands (Serial Monitor; type the command, then Enter):
 *   ?            Help and settings
 *   t            Transmit on/off
 *   e o a        Transmit in Even, Odd or All minutes
 *   A B C        Spacing, 9.375, 18.75 or 37.5 Hz
 *   1 2          Message length 14 or 28
 *   m text       Message, e.g.  m W7PUA DE W7SZ
 *   d call       ID call sign for the Morse ID, e.g. d W7PUA
 *   T hh:mm:ss   Set the clock to this UT, now
 *   + -          Clock 0.1 s later / earlier
 *   c            Print the clock
 *   x            Cancel the current transmission
 *   i            Modulator information
 */

#include "Arduino.h"
#include "OpenAudio_ArduinoLibrary.h"
#include "AudioStream_F32.h"
#include <Audio.h>
#include <TimeLib.h>

const float sample_rate_Hz = 48000.0f;
const int   audio_block_samples = 128;
AudioSettings_F32 audio_settings(sample_rate_Hz, audio_block_samples);

RadioPUA43Modulator_F32  PUA43Mod1(audio_settings);
radioCWModulator_F32     CW1(audio_settings);
AudioMixer4_F32          mixer4_1(audio_settings);
AudioOutputI2S_F32       audioOutI2S1(audio_settings);
AudioConnection_F32      patchCord1(PUA43Mod1, 0, mixer4_1, 0);
AudioConnection_F32      patchCord2(CW1, 0, mixer4_1, 1);
AudioConnection_F32      patchCord3(mixer4_1, 0, audioOutI2S1, 0);
AudioConnection_F32      patchCord4(mixer4_1, 0, audioOutI2S1, 1);
AudioControlSGTL5000     sgtl5000_1;

// The RTC holds local time after an upload.  Hours to ADD to get UT,
// for example 8 for PST, 7 for PDT.  0 once the RTC has been set to UT.
const int UTC_OFFSET_HOURS = 0;

char  idCall[16] = "W7PUA";
bool  txEnable = false;
char  txMinutes = 'e';            // 'e' even, 'o' odd, 'a' all
float level = 0.5f;               // Peak output, both tones

// ---------------- Clock ----------------
time_t   rtcLast = 0;             // RTC seconds at the last change
uint32_t msAtChange = 0;          // millis() at that change
int32_t  trim_ms = 0;             // + and - commands

time_t getTeensy3Time() { return Teensy3Clock.get(); }

// Catch the RTC seconds change, to know the time to 1 ms
void serviceClock(void) {
   time_t t = Teensy3Clock.get();
   if(t != rtcLast)
      {
      rtcLast = t;
      msAtChange = millis();
      }
   }

// UT, ms since 1970.  Valid once serviceClock() has seen a change.
uint64_t getUT_ms(void) {
   return 1000ULL*(uint64_t)(rtcLast + 3600L*UTC_OFFSET_HOURS)
          + (uint64_t)(millis() - msAtChange) + (int64_t)trim_ms;
   }

void printClock(void) {
   uint64_t t = getUT_ms();
   uint32_t daySec = (uint32_t)((t/1000ULL) % 86400ULL);
   char s[40];
   sprintf(s, "UT %02lu:%02lu:%02lu.%03lu  trim %+ld ms",
           (unsigned long)(daySec/3600), (unsigned long)((daySec/60)%60),
           (unsigned long)(daySec%60), (unsigned long)(t%1000ULL), (long)trim_ms);
   Serial.println(s);
   }

// ---------------- Commands ----------------
char cmd[48];
int  cmdLen = 0;

void printSettings(void) {
   char name[12];
   PUA43Mod1.getModeName(name);
   Serial.print("Mode ");         Serial.print(name);
   Serial.print("  Message |");   Serial.print(PUA43Mod1.getMessage());
   Serial.print("|  ID ");        Serial.println(idCall);
   Serial.print("Transmit ");     Serial.print(txEnable ? "ON" : "OFF");
   Serial.print(" in ");
   Serial.println(txMinutes == 'e' ? "even minutes" : (txMinutes == 'o' ? "odd minutes" : "every minute"));
   printClock();
   }

void printHelp(void) {
   Serial.println("? help  t tx on/off  e/o/a even/odd/all minutes  A/B/C spacing  1/2 length 14/28");
   Serial.println("m text  message    d call  ID    T hh:mm:ss set UT   +/- clock 0.1 s   c clock");
   Serial.println("x cancel   i info");
   printSettings();
   }

void doCommand(void) {
   char c = cmd[0];
   char* arg = cmd + 1;
   while(*arg == ' ')  arg++;
   if(c == '?')                   printHelp();
   else if(c == 't')              { txEnable = !txEnable;  printSettings(); }
   else if(c == 'e' || c == 'o' || c == 'a')  { txMinutes = c;  printSettings(); }
   else if(c >= 'A' && c <= 'C')  { PUA43Mod1.setSpacing(c);  printSettings(); }
   else if(c == '1')              { PUA43Mod1.setLength(14);  printSettings(); }
   else if(c == '2')              { PUA43Mod1.setLength(28);  printSettings(); }
   else if(c == 'm')              { PUA43Mod1.setMessage(arg);  printSettings(); }
   else if(c == 'd')              { strncpy(idCall, arg, 15);  idCall[15] = 0;  printSettings(); }
   else if(c == '+')              { trim_ms += 100;  printClock(); }
   else if(c == '-')              { trim_ms -= 100;  printClock(); }
   else if(c == 'c')              printClock();
   else if(c == 'x')              { PUA43Mod1.cancelTransmit();  Serial.println("Cancelled"); }
   else if(c == 'i')              PUA43Mod1.printInfo();
   else if(c == 'T')
      {
      int h, m, s;
      if(sscanf(arg, "%d:%d:%d", &h, &m, &s) == 3)
         {
         time_t now = Teensy3Clock.get();
         time_t day = now - (now % 86400);
         Teensy3Clock.set(day + 3600L*h + 60L*m + s - 3600L*UTC_OFFSET_HOURS);
         setTime(Teensy3Clock.get());
         trim_ms = 0;
         Serial.println("RTC set");
         }
      else
         Serial.println("Use T hh:mm:ss");
      }
   }

void readCommands(void) {
   while(Serial.available())
      {
      char c = Serial.read();
      if(c == '\r' || c == '\n')
         {
         if(cmdLen > 0)
            {
            cmd[cmdLen] = 0;
            doCommand();
            cmdLen = 0;
            }
         }
      else if(cmdLen < (int)sizeof(cmd) - 1)
         cmd[cmdLen++] = c;
      }
   }

// ---------------- Setup and loop ----------------
void setup(void) {
   Serial.begin(9600);  delay(500);
   Serial.println("PUA43Transmit.ino");
   setSyncProvider(getTeensy3Time);
   AudioMemory_F32(20, audio_settings);
   AudioMemory(10);
   sgtl5000_1.enable();

   mixer4_1.gain(0, 1.0f);           // PUA43 message
   mixer4_1.gain(1, 1.0f);           // Tuning tone and ID
   PUA43Mod1.setSpacing('A');
   PUA43Mod1.setLength(14);
   PUA43Mod1.setMessage("W7PUA DE W7SZ");
   PUA43Mod1.amplitude(level);
   CW1.setFrequency(PUA43_TUNE_HZ);  // 375 Hz, as the DSP-10
   CW1.setCWSpeedWPM(25);
   CW1.amplitude(level);
   printHelp();
   }

uint32_t lastMinute = 0xFFFFFFFF;
bool     txThisMinute = false;
bool     tuneOn = false;

void loop(void) {
   readCommands();
   serviceClock();

   uint64_t t = getUT_ms();
   uint32_t minuteNum = (uint32_t)(t/60000ULL);         // Minutes since 1970
   uint32_t msInMinute = (uint32_t)(t % 60000ULL);
   uint16_t minuteOfDay = (uint16_t)(minuteNum % 1440);

   // Top of the minute.  Only start if on time (within 0.5 s).
   if(minuteNum != lastMinute)
      {
      lastMinute = minuteNum;
      bool myMinute = (txMinutes == 'a') || ((minuteNum & 1) == (txMinutes == 'o' ? 1u : 0u));
      txThisMinute = txEnable && myMinute && msInMinute < 500;
      if(txThisMinute)
         {
         // PTT on would go here
         CW1.enableManualCW(false);
         PUA43Mod1.startMinute(minuteOfDay);
         char s[40];
         sprintf(s, "Tx %02u:%02u UT  R=%u  |", minuteOfDay/60, minuteOfDay%60, PUA43Mod1.getStir());
         Serial.print(s);  Serial.print(PUA43Mod1.getMessage());  Serial.println("|");
         }
      }

   // 56 s: ID every 5 minutes, otherwise the tuning tone until 59.7 s
   if(txThisMinute && msInMinute >= 56000 && msInMinute < 56500 && !tuneOn)
      {
      tuneOn = true;
      if(minuteOfDay % 5 == 0)
         CW1.sendStringCW(idCall);
      else
         {
         CW1.enableManualCW(true);
         CW1.manualCWKey(true);
         }
      }
   if(tuneOn && msInMinute >= 59700)
      {
      tuneOn = false;
      CW1.manualCWKey(false);
      // PTT off would go here, after the tone has ramped down
      }
   }
