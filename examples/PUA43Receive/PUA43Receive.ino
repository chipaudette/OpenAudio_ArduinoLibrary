/*
 * PUA43Receive.ino
 *
 * Receives the PUA43 weak signal mode of the DSP-10, using
 * RadioPUA43Demodulator_F32.  Input is the left channel of the Teensy Audio
 * Adaptor line input (SGTL5000).  Teensy 4.x.
 * This INO is in the public domain.
 *
 * Each receive minute adds into the message estimate.  At the end of the
 * minute it prints the most likely message, the confidence of each
 * character (0 low, 1, 2 high), the second most likely message, and the
 * tuning tone frequency error.  The estimate keeps improving, minute
 * after minute, until it is cleared with r.  Expect several minutes for
 * a weak signal: in simulation, with 14 characters and A spacing, a
 * -30 dB signal (in 2500 Hz) copied fully in 2 to 5 minutes, and 28
 * characters in about 8.  With noise alone, no character reaches level 2.
 *
 * TIME.  As PUA43Transmit.ino: the Teensy RTC, with UTC_OFFSET_HOURS or
 * the T command, trimmed with + and -.  For EME, set the path delay with
 * w, for example w 2500, so that each minute starts that much later.
 *
 * Input level: use p to show the peak level.  With the receiver
 * connected and no signal, aim for about 0.05 to 0.3.
 *
 * Serial commands (Serial Monitor; type the command, then Enter):
 *   ?            Help and settings
 *   e o a        Receive in Even, Odd or All minutes
 *   A B C        Spacing (clears the estimate)
 *   1 2          Message length 14 or 28 (clears the estimate)
 *   r            Clear the message estimate
 *   u            Clear the tuning trace
 *   s            Print the estimate now
 *   v            Verbose: print the estimate after every 2 s slot, on/off
 *   g            Print the tuning trace
 *   w ms         Path delay, ms, 0 to 5000  (EME about 2500)
 *   T hh:mm:ss   Set the clock to this UT, now
 *   + -          Clock 0.1 s later / earlier
 *   c            Print the clock
 *   p            Input peak level
 *   i            Demodulator information
 */

#include "Arduino.h"
#include "OpenAudio_ArduinoLibrary.h"
#include "AudioStream_F32.h"
#include <Audio.h>
#include <TimeLib.h>

const float sample_rate_Hz = 48000.0f;
const int   audio_block_samples = 128;
AudioSettings_F32 audio_settings(sample_rate_Hz, audio_block_samples);

AudioInputI2S_F32          audioInI2S1(audio_settings);
RadioPUA43Demodulator_F32  PUA43Demod1(audio_settings);
AudioConnection_F32        patchCord1(audioInI2S1, 0, PUA43Demod1, 0);
AudioControlSGTL5000       sgtl5000_1;

// The RTC holds local time after an upload.  Hours to ADD to get UT.
const int UTC_OFFSET_HOURS = 0;

char     rxMinutes = 'o';         // 'e' even, 'o' odd, 'a' all
uint32_t pathDelay_ms = 0;
bool     verbose = false;
pua43Result res;

// ---------------- Clock (as PUA43Transmit.ino) ----------------
time_t   rtcLast = 0;
uint32_t msAtChange = 0;
int32_t  trim_ms = 0;

time_t getTeensy3Time() { return Teensy3Clock.get(); }

void serviceClock(void) {
   time_t t = Teensy3Clock.get();
   if(t != rtcLast)
      {
      rtcLast = t;
      msAtChange = millis();
      }
   }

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

// ---------------- Printing ----------------
void printEstimate(uint16_t minuteOfDay) {
   char name[12], s[80];
   PUA43Demod1.getResults(&res);
   PUA43Demod1.getModeName(name);
   sprintf(s, "%02u:%02u UT  %s  R=%u  minutes %lu  messages %lu  gain %.1f dB",
           minuteOfDay/60, minuteOfDay%60, name, res.stir,
           (unsigned long)res.nMinutes, (unsigned long)res.nMessages, res.integrationGain_dB);
   Serial.println(s);
   Serial.print("  Best   |");  Serial.print(res.best);  Serial.println("|");
   Serial.print("  Level  |");
   for(int p=0; p<res.length; p++)  Serial.print(res.level[p]);
   Serial.println("|");
   Serial.print("  Second |");  Serial.print(res.second);  Serial.println("|");
   // Average SNR estimate over the positions at level 2
   float sn = 0.0f;  int n = 0;
   for(int p=0; p<res.length; p++)
      if(res.level[p] == 2)  { sn += res.snr2500[p];  n++; }
   if(n > 0)
      { sprintf(s, "  SNR about %.1f dB in 2500 Hz", sn/n);  Serial.println(s); }
   if(res.tuneCount > 0)
      {
      sprintf(s, "  Tuning %.0f Hz: peak %.1f dB, error %+.2f Hz (%lu periods)",
              res.tuneCenter_Hz, res.tunePeak_dB, res.freqError_Hz,
              (unsigned long)res.tuneCount);
      Serial.println(s);
      }
   }

void printTuning(void) {
   char s[100];
   PUA43Demod1.getResults(&res);
   if(res.tuneCount == 0)
      { Serial.println("No tuning data yet");  return; }
   Serial.println("Tuning trace, Hz from 375 and dB:");
   for(int k=0; k<PUA43_TUNE_POINTS; k+=2)
      {
      float f = res.tuneStep_Hz*(k - PUA43_TUNE_POINTS/2);
      int bars = (int)(2.0f*(res.tune_dB[k] + 3.0f));
      if(bars < 0)  bars = 0;
      if(bars > 60) bars = 60;
      sprintf(s, "%+7.2f %6.1f ", f, res.tune_dB[k]);
      Serial.print(s);
      for(int b=0; b<bars; b++)  Serial.print('*');
      Serial.println();
      }
   }

// ---------------- Commands ----------------
char cmd[48];
int  cmdLen = 0;

void printSettings(void) {
   char name[12];
   PUA43Demod1.getModeName(name);
   Serial.print("Mode ");    Serial.print(name);
   Serial.print("  Receive in ");
   Serial.print(rxMinutes == 'e' ? "even minutes" : (rxMinutes == 'o' ? "odd minutes" : "every minute"));
   Serial.print("  Path delay ");  Serial.print(pathDelay_ms);  Serial.println(" ms");
   printClock();
   }

void printHelp(void) {
   Serial.println("? help  e/o/a even/odd/all minutes  A/B/C spacing  1/2 length 14/28");
   Serial.println("r clear estimate  u clear tuning  s show  v verbose  g tuning trace  w ms path delay");
   Serial.println("T hh:mm:ss set UT  +/- clock 0.1 s  c clock  p peak  i info");
   printSettings();
   }

void doCommand(void) {
   char c = cmd[0];
   char* arg = cmd + 1;
   while(*arg == ' ')  arg++;
   uint16_t mod = (uint16_t)((getUT_ms()/60000ULL) % 1440);
   if(c == '?')                   printHelp();
   else if(c == 'e' || c == 'o' || c == 'a')  { rxMinutes = c;  printSettings(); }
   else if(c >= 'A' && c <= 'C')  { PUA43Demod1.setSpacing(c);  printSettings(); }
   else if(c == '1')              { PUA43Demod1.setLength(14);  printSettings(); }
   else if(c == '2')              { PUA43Demod1.setLength(28);  printSettings(); }
   else if(c == 'r')              { PUA43Demod1.clearIntegration();  Serial.println("Estimate cleared"); }
   else if(c == 'u')              { PUA43Demod1.clearTuning();  Serial.println("Tuning cleared"); }
   else if(c == 's')              printEstimate(mod);
   else if(c == 'v')              { verbose = !verbose;  Serial.println(verbose ? "Verbose on" : "Verbose off"); }
   else if(c == 'g')              printTuning();
   else if(c == 'w')              { pathDelay_ms = constrain(atoi(arg), 0, 5000);  printSettings(); }
   else if(c == '+')              { trim_ms += 100;  printClock(); }
   else if(c == '-')              { trim_ms -= 100;  printClock(); }
   else if(c == 'c')              printClock();
   else if(c == 'p')              { Serial.print("Peak: ");  Serial.println(PUA43Demod1.getPeak(), 4); }
   else if(c == 'i')              PUA43Demod1.printInfo();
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
   Serial.println("PUA43Receive.ino");
   setSyncProvider(getTeensy3Time);
   AudioMemory_F32(20, audio_settings);
   AudioMemory(10);
   sgtl5000_1.enable();
   sgtl5000_1.inputSelect(AUDIO_INPUT_LINEIN);

   PUA43Demod1.setSpacing('A');
   PUA43Demod1.setLength(14);
   printHelp();
   }

uint32_t lastMinute = 0xFFFFFFFF;
uint16_t rxMinuteOfDay = 0;

void loop(void) {
   readCommands();
   serviceClock();

   // Receive timing runs pathDelay_ms behind UT
   uint64_t t = getUT_ms() - pathDelay_ms;
   uint32_t minuteNum = (uint32_t)(t/60000ULL);
   uint32_t msInMinute = (uint32_t)(t % 60000ULL);

   if(minuteNum != lastMinute)
      {
      lastMinute = minuteNum;
      bool myMinute = (rxMinutes == 'a') || ((minuteNum & 1) == (rxMinutes == 'o' ? 1u : 0u));
      if(myMinute && msInMinute < 500)           // Only start on time
         {
         rxMinuteOfDay = (uint16_t)(minuteNum % 1440);
         PUA43Demod1.startMinute(rxMinuteOfDay);
         }
      }

   if(PUA43Demod1.available())
      {
      PUA43Demod1.getResults(&res);
      if(res.slot == PUA43_MSG_SLOTS)            // End of minute (tuning period)
         printEstimate(rxMinuteOfDay);
      else if(verbose)
         {
         Serial.print("  slot ");  Serial.print(res.slot);
         Serial.print(" |");  Serial.print(res.best);  Serial.println("|");
         }
      }
   }
