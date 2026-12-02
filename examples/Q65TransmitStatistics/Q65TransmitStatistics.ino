/*
 * Q65TransmitStatistics.ino     TEST ONLY
 *
 * Automated transmissions for measuring the decode probability of the
 * WSJT-X Q65 decoder.  A test plan, in the file Q65StatisticsPlan.h in
 * this directory, lists one or more tests.  Each test is a number of
 * transmissions with constant settings (mode, SNR, fading ...).  The
 * transmissions are logged with their T/R period start times, so the
 * fraction decoded can be found from the WSJT-X ALL.TXT file.  Runs can
 * take hours, and need no attention once started.
 * See Q65StatisticsPlan.h for how to set up and run a test.
 *
 * Based on Q65TransmitFading.ino, without the spectrum analyzer.
 * Transmits using RadioQ65ModulatorFading_F32, which adds Rayleigh (or
 * Rician) fading with Doppler spread.  Gaussian white noise from
 * AudioSynthGaussian_F32 is added at a set signal-to-noise ratio.
 * Output is on both I2S channels (Teensy Audio Adaptor, SGTL5000).
 * This INO is in the public domain.
 *
 * SNR is as defined by WSJT: signal power divided by the noise power in
 * a 2500 Hz bandwidth.  It is adjustable from -45 to 0 dB.
 *
 * SNR calibration.  AudioSynthGaussian_F32 makes white noise with standard
 * deviation sd, so its power sd^2 is spread evenly from 0 to fs/2.  The
 * noise power in 2500 Hz is then  Pn = sd^2 * 2500/(fs/2).  The Q65 signal
 * is constant amplitude, so for peak amplitude A its power is Ps = A^2/2.
 * Setting Ps/Pn = SNR gives
 *       A = sd * sqrt(10000 * SNR / fs)       (SNR as a power ratio)
 * The noise level stays fixed at noiseSD and the signal amplitude is set
 * from the SNR.  At 48 kHz and noiseSD = 0.1, A = 0.0456 for 0 dB and
 * 0.00026 for -45 dB.  The noise peak never exceeds 6*sd (it is the
 * sum of 12 uniform samples), so the output cannot clip for sd up to 0.15.
 *
 * With fading, the SNR is the average SNR: the average of |g|^2 is 1.
 *
 * Noise is on all the time, as on a real band.
 *
 * Timing: this INO keeps its own clock, zeroed by '=', which also starts
 * the run.  Press '=' at the top of a UTC minute that is a multiple of
 * 10, so that the period boundaries agree with WSJT-X for all T/R
 * periods.  Transmissions start getTxDelay_ms() into the period, as
 * WSJT-X does.
 *
 * Log lines.  Each transmission prints one line, tab separated:
 *   TX  entry  n/nTx  UTC hhmmss  +elapsed  mode  message
 * The time is the start of the T/R period, the same time that ALL.TXT
 * shows for a decode.  UTC is printed only if clockZeroUTC_hour is set in
 * the plan file; otherwise it shows "------".  The start of each entry
 * prints a line beginning "# ENTRY" with all of its settings.  The end of
 * the run prints "# RUN COMPLETE".
 *
 * Serial commands (Serial Monitor).  Type the command and press Enter;
 * Teensy USB serial sends the characters on Enter.  Any line ending
 * setting works:
 *   ?         Help, the test plan schedule and the run status
 *   =         Zero the clock and start (or restart) the run
 *   x         Stop the run, and cancel any transmission
 *   i         Print modulator information
 *   f         Print fading information
 */

#include "Arduino.h"
#include "OpenAudio_ArduinoLibrary.h"
#include "AudioStream_F32.h"
#include <Audio.h>

const float sample_rate_Hz = 48000.0f;
const int   audio_block_samples = 128;
AudioSettings_F32 audio_settings(sample_rate_Hz, audio_block_samples);

AudioSynthGaussian_F32  GaussianWhiteNoise1(audio_settings);
RadioQ65ModulatorFading_F32 Q65Mod1(audio_settings);
AudioMixer4_F32         mixer4_1(audio_settings);
AudioOutputI2S_F32      audioOutI2S1(audio_settings);
AudioConnection_F32     patchCord1(GaussianWhiteNoise1, 0, mixer4_1, 0);
AudioConnection_F32     patchCord2(Q65Mod1, 0, mixer4_1, 1);
AudioConnection_F32     patchCord3(mixer4_1, 0, audioOutI2S1, 0);
AudioConnection_F32     patchCord4(mixer4_1, 0, audioOutI2S1, 1);
AudioControlSGTL5000    sgtl5000_1;

// Noise standard deviation.  The SNR calculation uses this value, so it
// can be changed without breaking the calibration.  Keep it at 0.15 or
// less to avoid clipping.
const float noiseSD = 0.1f;

const float snrMin_dB = -45.0f;
const float snrMax_dB =   0.0f;
float snr_dB = -10.0f;

// ---------------- Test plan ----------------
#define RANDOM_MESSAGE  NULL

struct Q65StatTest {
   uint16_t    startTime_min;   // Earliest start, minutes after '='
   uint16_t    period_s;        // 15, 30, 60, 120 or 300
   char        submode;         // 'A' to 'E'
   uint16_t    nTx;             // Number of transmissions
   bool        everyPeriod;     // false = even periods only
   const char* message;         // Fixed message, or RANDOM_MESSAGE
   float       f0_Hz;           // Sync tone frequency
   float       snr_dB;          // SNR in 2500 Hz
   float       spread_Hz;       // Doppler spread, 0 = no fading
   uint16_t    shape;           // Q65_SPREAD_GAUSS or Q65_SPREAD_LORENTZ
   float       ricianK;         // 0 = Rayleigh
   float       offset_Hz;       // Doppler offset
   float       drift_HzPerSec;  // Doppler drift
   };

#include "Q65StatisticsPlan.h"

const int nEntries = sizeof(testPlan)/sizeof(testPlan[0]);
#define MAX_ENTRIES 100
int32_t  firstPeriod[MAX_ENTRIES];    // Period number of first Tx, per entry
uint32_t entryStart_s[MAX_ENTRIES];   // Start and end, seconds after '='
uint32_t entryEnd_s[MAX_ENTRIES];
bool     planOK = false;

// ---------------- Run state ----------------
bool     runActive = false;
int      entryNum = 0;                // Entry being run
int      txDone = 0;                  // Transmissions done in this entry
bool     entryApplied = false;        // Settings loaded for this entry
uint32_t clockBase_ms = 0;            // millis() at clock zero
char     txMessage[38];

// ---------------- Random messages ----------------
uint32_t rngState = 1;

uint32_t rnd(void) {                  // xorshift32
   rngState ^= rngState << 13;
   rngState ^= rngState >> 17;
   rngState ^= rngState << 5;
   return rngState;
   }

char rndLetter(char _first, char _last)  { return (char)(_first + rnd() % (_last - _first + 1)); }
char rndDigit(char _first, char _last)   { return rndLetter(_first, _last); }

// A random 5-character call from Canada, the USA or Mexico, into _s[6].
void randomCall(char* _s) {
   uint32_t country = rnd() % 3;
   if(country == 0)                   // Canada, 2x2, such as VE7NX
      {
      const char* pre[4] = {"VE", "VA", "VO", "VY"};
      const char* p = pre[rnd() % 4];
      _s[0] = p[0];  _s[1] = p[1];
      _s[2] = rndDigit('1', '9');
      _s[3] = rndLetter('A', 'Z');  _s[4] = rndLetter('A', 'Z');
      }
   else if(country == 1)              // USA
      {
      const char pre1[3] = {'K', 'N', 'W'};
      if(rnd() % 2)                   // 1x3, such as W7PUA
         {
         _s[0] = pre1[rnd() % 3];
         _s[1] = rndDigit('0', '9');
         _s[2] = rndLetter('A', 'Z');
         }
      else                            // 2x2, such as WB4TJ or AA7XY
         {
         if(rnd() % 4 == 0)  { _s[0] = 'A';  _s[1] = rndLetter('A', 'L'); }
         else                { _s[0] = pre1[rnd() % 3];  _s[1] = rndLetter('A', 'Z'); }
         _s[2] = rndDigit('0', '9');
         }
      _s[3] = rndLetter('A', 'Z');  _s[4] = rndLetter('A', 'Z');
      }
   else                               // Mexico, 2x2, XA to XI, such as XE2KQ
      {
      _s[0] = 'X';
      _s[1] = rndLetter('A', 'I');
      _s[2] = rndDigit('1', '9');
      _s[3] = rndLetter('A', 'Z');  _s[4] = rndLetter('A', 'Z');
      }
   _s[5] = 0;
   }

// "CALL1 CALL2 GRID" with random calls and a random 4-character grid
void randomMessage(char* _msg) {
   char c1[6], c2[6], g[5];
   randomCall(c1);
   do { randomCall(c2); } while(strcmp(c1, c2) == 0);
   do {
      g[0] = rndLetter('A', 'R');  g[1] = rndLetter('A', 'R');
      g[2] = rndDigit('0', '9');   g[3] = rndDigit('0', '9');
      g[4] = 0;
      } while(strcmp(g, "RR73") == 0);   // RR73 is a message, not a grid
   sprintf(_msg, "%s %s %s", c1, c2, g);
   }

// ---------------- Settings ----------------

// Set the signal amplitude for the SNR in a 2500 Hz bandwidth
void setSNR(float _snr_dB) {
   if(_snr_dB < snrMin_dB) _snr_dB = snrMin_dB;
   if(_snr_dB > snrMax_dB) _snr_dB = snrMax_dB;
   snr_dB = _snr_dB;
   float snrRatio = powf(10.0f, 0.1f*snr_dB);
   Q65Mod1.amplitude(noiseSD*sqrtf(10000.0f*snrRatio/sample_rate_Hz));
   }

// Load the settings of entry _e into the modulator.  Call only when
// not transmitting.  Returns false if any setting is refused.
bool applyEntry(int _e) {
   bool ok = true;
   ok &= Q65Mod1.setPeriod(testPlan[_e].period_s);
   ok &= Q65Mod1.setSubmode(testPlan[_e].submode);
   ok &= Q65Mod1.setDopplerSpread_Hz(testPlan[_e].spread_Hz);
   ok &= Q65Mod1.setSpreadShape(testPlan[_e].shape);
   Q65Mod1.setSyncFrequency(testPlan[_e].f0_Hz);
   Q65Mod1.setRicianK(testPlan[_e].ricianK);
   Q65Mod1.setDopplerOffset_Hz(testPlan[_e].offset_Hz);
   Q65Mod1.setDopplerRate_HzPerSec(testPlan[_e].drift_HzPerSec);
   setSNR(testPlan[_e].snr_dB);
   return ok;
   }

// ---------------- Plan checking and schedule ----------------

bool validPeriod(uint16_t _p) {
   return _p==15 || _p==30 || _p==60 || _p==120 || _p==300;
   }

// Check every entry and work out the schedule.  Returns true if all OK.
bool checkPlan(void) {
   bool ok = true;
   if(nEntries > MAX_ENTRIES)
      {
      Serial.printf("PLAN ERROR: %d entries, the limit is %d\n", nEntries, MAX_ENTRIES);
      return false;
      }
   uint32_t tFree_ms = 0;             // When the previous entry is done
   for(int e=0; e<nEntries; e++)
      {
      char sm = testPlan[e].submode;
      if(sm >= 'a' && sm <= 'e')  sm -= ('a' - 'A');
      if(!validPeriod(testPlan[e].period_s))
         { Serial.printf("PLAN ERROR entry %d: period %d s\n", e+1, testPlan[e].period_s);  ok = false; }
      if(sm < 'A' || sm > 'E')
         { Serial.printf("PLAN ERROR entry %d: submode %c\n", e+1, testPlan[e].submode);  ok = false; }
      if(testPlan[e].nTx < 1)
         { Serial.printf("PLAN ERROR entry %d: nTx must be 1 or more\n", e+1);  ok = false; }
      if(testPlan[e].snr_dB < snrMin_dB || testPlan[e].snr_dB > snrMax_dB)
         { Serial.printf("PLAN ERROR entry %d: SNR %.1f dB, range is %.0f to %.0f\n",
              e+1, testPlan[e].snr_dB, snrMin_dB, snrMax_dB);  ok = false; }
      if(testPlan[e].spread_Hz < 0.0f || testPlan[e].spread_Hz > 50.0f)
         { Serial.printf("PLAN ERROR entry %d: spread %.2f Hz, range is 0 to 50\n", e+1, testPlan[e].spread_Hz);  ok = false; }
      if(testPlan[e].shape > 1)
         { Serial.printf("PLAN ERROR entry %d: shape\n", e+1);  ok = false; }
      if(testPlan[e].ricianK < 0.0f)
         { Serial.printf("PLAN ERROR entry %d: Rician K must be 0 or more\n", e+1);  ok = false; }
      if(testPlan[e].message != RANDOM_MESSAGE && strlen(testPlan[e].message) > 37)
         { Serial.printf("PLAN ERROR entry %d: message too long\n", e+1);  ok = false; }
      if(!ok) continue;

      // Schedule.  Period numbers count from '=' in units of this period.
      uint32_t per_ms = 1000UL*testPlan[e].period_s;
      uint32_t earliest_ms = 60000UL*testPlan[e].startTime_min;
      if(tFree_ms > earliest_ms)  earliest_ms = tFree_ms;
      int32_t p = (earliest_ms + per_ms - 1)/per_ms;      // First period at or after
      if(!testPlan[e].everyPeriod && (p % 2) != 0)  p++;  // Even periods only
      int32_t step = testPlan[e].everyPeriod ? 1 : 2;
      int32_t pLast = p + step*(testPlan[e].nTx - 1);
      firstPeriod[e] = p;
      entryStart_s[e] = (uint32_t)p*testPlan[e].period_s;
      entryEnd_s[e] = (uint32_t)(pLast + 1)*testPlan[e].period_s;
      tFree_ms = 1000UL*entryEnd_s[e];
      }
   return ok;
   }

// hh:mm:ss of _s seconds, into _str[9]
void hms(uint32_t _s, char* _str) {
   sprintf(_str, "%02lu:%02lu:%02lu", (unsigned long)(_s/3600), (unsigned long)((_s/60)%60),
           (unsigned long)(_s%60));
   }

// UTC hhmmss for _s seconds after '=', into _str[7].  "------" if not set.
void utcString(uint32_t _s, char* _str) {
   if(clockZeroUTC_hour < 0)
      {
      strcpy(_str, "------");
      return;
      }
   uint32_t u = (3600UL*clockZeroUTC_hour + 60UL*clockZeroUTC_min + _s) % 86400UL;
   sprintf(_str, "%02lu%02lu%02lu", (unsigned long)(u/3600), (unsigned long)((u/60)%60),
           (unsigned long)(u%60));
   }

void printEntry(int _e) {
   char t1[10], t2[10];
   hms(entryStart_s[_e], t1);
   hms(entryEnd_s[_e], t2);
   Serial.printf("# ENTRY %d  start +%s  end +%s  Q65-%d%c  nTx %d  %s  msg %s\n",
      _e+1, t1, t2, testPlan[_e].period_s, testPlan[_e].submode, testPlan[_e].nTx,
      testPlan[_e].everyPeriod ? "every period" : "even periods",
      testPlan[_e].message == RANDOM_MESSAGE ? "RANDOM" : testPlan[_e].message);
   Serial.printf("#   f0 %.1f Hz  SNR %.1f dB  spread %.2f Hz %s  K %.2f  offset %.2f Hz  drift %.3f Hz/s\n",
      testPlan[_e].f0_Hz, testPlan[_e].snr_dB, testPlan[_e].spread_Hz,
      testPlan[_e].shape == Q65_SPREAD_GAUSS ? "Gaussian" : "Lorentzian",
      testPlan[_e].ricianK, testPlan[_e].offset_Hz, testPlan[_e].drift_HzPerSec);
   }

void printPlan(void) {
   Serial.printf("# Test plan: %d entries.  Times are after '='.\n", nEntries);
   for(int e=0; e<nEntries; e++)
      printEntry(e);
   if(planOK)
      {
      char t[10];
      hms(entryEnd_s[nEntries - 1], t);
      Serial.printf("# Total run time %s\n", t);
      }
   }

void printStatus(void) {
   if(!planOK)
      Serial.println("Plan has errors, fix Q65StatisticsPlan.h");
   else if(!runActive)
      Serial.println("Run stopped.  Press = at hh:00, hh:10 ... UTC to start.");
   else
      {
      char t[10];
      hms((millis() - clockBase_ms)/1000, t);
      Serial.printf("Running +%s  entry %d of %d  %d of %d sent\n",
         t, entryNum+1, nEntries, txDone, testPlan[entryNum].nTx);
      }
   }

void printHelp(void) {
   Serial.println("Commands (type the command, then press Enter):");
   Serial.println("  ?    Help, the test plan schedule and the run status");
   Serial.println("  =    Zero the clock and start (or restart) the run.  Press at the");
   Serial.println("       top of a UTC minute that is a multiple of 10 (hh:00, hh:10 ...)");
   Serial.println("  x    Stop the run, and cancel any transmission");
   Serial.println("  i    Print modulator information");
   Serial.println("  f    Print fading information");
   printPlan();
   printStatus();
   }

void setup(void) {
   Serial.begin(9600);
   // Wait up to 5 s for the Serial Monitor, so the plan printout is seen
   while(!Serial && millis() < 5000) ;
   delay(100);
   Serial.println("Q65TransmitStatistics.ino  TEST ONLY");
   AudioMemory_F32(20, audio_settings);
   AudioMemory(10);
   sgtl5000_1.enable();

   mixer4_1.gain(0, 1.0f);    // Noise
   mixer4_1.gain(1, 1.0f);    // Q65 signal
   GaussianWhiteNoise1.amplitude(noiseSD);
   Q65Mod1.setRampTime_ms(20.0f);

   planOK = checkPlan();
   if(planOK)  applyEntry(0);
   clockBase_ms = millis();
   printHelp();
   }

void loop(void) {
   if(Serial.available())
      {
      char c = Serial.read();
      if(c == '?')                    printHelp();
      else if(c == '=')
         {
         Q65Mod1.cancelTransmit();
         clockBase_ms = millis();
         if(planOK)
            {
            rngState = (randomSeedQ65 == 0) ? 1 : randomSeedQ65;
            Q65Mod1.setSeed(randomSeedQ65);
            runActive = true;
            entryNum = 0;
            txDone = 0;
            entryApplied = false;
            Serial.println("# Clock zeroed, RUN START");
            }
         else
            Serial.println("Clock zeroed.  Plan has errors, not started");
         }
      else if(c == 'x')
         {
         Q65Mod1.cancelTransmit();
         if(runActive)  Serial.println("# RUN STOPPED");
         runActive = false;
         }
      else if(c == 'i')               Q65Mod1.printQ65TransmitInfo();
      else if(c == 'f')               Q65Mod1.printQ65FadingInfo();
      }

   if(!runActive)  return;

   // Load the settings for this entry once the transmitter is free
   if(!entryApplied)
      {
      if(Q65Mod1.Q65TransmitBusy())  return;
      if(!applyEntry(entryNum))
         {
         Serial.printf("# ERROR: entry %d settings refused, run stopped\n", entryNum+1);
         runActive = false;
         return;
         }
      entryApplied = true;
      printEntry(entryNum);
      }

   // T/R period timing.  The next transmission is in period number pTx.
   uint32_t t_ms = millis() - clockBase_ms;
   uint32_t period_ms = 1000UL*testPlan[entryNum].period_s;
   int32_t  step = testPlan[entryNum].everyPeriod ? 1 : 2;
   int32_t  pTx = firstPeriod[entryNum] + step*txDone;
   uint32_t txTime_ms = (uint32_t)pTx*period_ms + Q65Mod1.getTxDelay_ms();
   bool     sent = false;
   bool     missed = false;

   if(t_ms >= txTime_ms + 1000UL)            // Too late for this period
      missed = true;
   else if(t_ms >= txTime_ms)
      {
      if(Q65Mod1.Q65TransmitBusy())
         return;                            // Wait, within the 1 s window
      // PTT on would go here
      if(testPlan[entryNum].message == RANDOM_MESSAGE)
         randomMessage(txMessage);
      else
         {
         strncpy(txMessage, testPlan[entryNum].message, 37);
         txMessage[37] = 0;
         }
      if(Q65Mod1.sendData(txMessage))
         sent = true;
      else
         missed = true;
      }

   if(sent || missed)
      {
      char utc[8], el[10], name[12];
      uint32_t pStart_s = (uint32_t)pTx*testPlan[entryNum].period_s;
      utcString(pStart_s, utc);
      hms(pStart_s, el);
      Q65Mod1.getModeName(name);
      txDone++;
      if(sent)
         Serial.printf("TX\t%d\t%d/%d\t%s\t+%s\t%s\t%s\n", entryNum+1, txDone,
            testPlan[entryNum].nTx, utc, el, name, txMessage);
      else
         Serial.printf("# MISSED\t%d\t%d/%d\t%s\t+%s\t%s\n", entryNum+1, txDone,
            testPlan[entryNum].nTx, utc, el, name);
      if(txDone >= testPlan[entryNum].nTx)    // Entry finished
         {
         entryNum++;
         txDone = 0;
         entryApplied = false;
         if(entryNum >= nEntries)
            {
            runActive = false;
            Serial.println("# RUN COMPLETE");
            }
         }
      }
   }
