/*
 * Q65Loopback.ino     TEST ONLY
 *
 * Produce Q65 transmit/receive statistics in one Teensy, with no radio
 * and no cable.  RadioQ65ModulatorFading_F32 makes the Q65 signal,
 * Gaussian white noise from AudioSynthGaussian_F32 is added at a set SNR,
 * and the sum goes straight into RadioQ65Demodulator_F32.  RadioQ65Decoder,
 * called from loop(), decodes it.  Each decode is checked against the
 * message sent in that T/R period.
 *
 * The test points are set by the array testPlan[] in Q65LoopbackPlan.h,
 * which has the same layout as Q65StatisticsPlan.h for
 * Q65TransmitStatistics.ino, changed for the self-contained clock and
 * with receiver settings added.  See that file for how to set up a run.
 * The same plan can instead be read from a text file on an SD card, with
 * the 'l' command, to change plans without recompiling.
 * At power up the INO is idle.  '=' zeroes the clock and starts the run,
 * which then runs every entry in turn with no attention, and prints one
 * RESULT line per entry, then all of the RESULT lines again as a table
 * at the end.
 *
 * Audio graph:
 *
 *   GaussianWhiteNoise1 --> mixer4_1 ch 0 ---+--> Q65Demod1 --> (ring) --> Q65Dec
 *   Q65Mod1 (fading) -----> mixer4_1 ch 1    +--> audioOutI2S1 L and R
 *
 * The same sum goes to both I2S outputs (Teensy Audio Adaptor), to listen
 * to.  The I2S output also clocks the audio library.
 * Teensy 4.x.  This INO is in the public domain.
 * The audio can be fed to an independent WSJT-X program set to Q65
 * and the same sub-mode as used here.  This allows testing of both the
 * Teensy and WSJT-X Q65 Receive Decoders.
 *
 * SNR is as defined by WSJT: signal power divided by the noise power in
 * a 2500 Hz bandwidth.  As in Q65TransmitStatistics.ino, the noise
 * standard deviation stays at noiseSD and the signal amplitude is
 *       A = noiseSD * sqrt(10000 * SNR / fs)    (SNR as a power ratio)
 * With fading, this is the average SNR (the average of |g|^2 is 1).
 *
 * Timing.  The transmitter and receiver share one clock, zeroed by '='.
 * To compare with WSJT-X (fed from the audio output), press '=' at the
 * top of a UTC minute that is a multiple of 10 (hh:00, hh:10 ...), so
 * the T/R periods, even and odd, agree with WSJT-X for every period
 * length.  The clock is not reset between entries; each entry starts at
 * the first period of its own length (an even one for even-only entries)
 * after the previous entry is done, so it stays in step with WSJT-X.
 * The decoder is started at the top of each T/R period, and
 * transmissions start getTxDelay_ms() into the period, as WSJT-X does,
 * so the reported DT should be near 0.  If a decode is still running at
 * the start of the next period, that period is skipped ("# LATE") and
 * the transmission moves to a later period, so every entry sends its
 * full nTx.
 *
 * LED (pin 13) shows the clock.  Before '=': a short flash twice a
 * second.  After '=': ON for even T/R periods and OFF for odd ones, using
 * the period of the current entry (or of the last entry run, once the run
 * is over).  For 30 s periods it is on 30 s and off 30 s, and the change
 * should line up with the WSJT-X period changes.  Pin 13 is also the SD
 * card SCK on the Audio Adaptor; see Plan files, below.
 *
 * Log lines, tab separated (lines starting with # are comments):
 *   TX      entry  n/nTx  UTC  +elapsed  mode  message
 *   RX      entry  period  SNR  DT  freq  message  q<AP>  nAvg  spread  OK|FALSE
 *   MISS    entry  period  message
 *   RESULT  see printResultHeader() for the columns
 * In TX lines, UTC (hhmmss) and +elapsed (hh:mm:ss since '=') are the
 * start of the T/R period, the time WSJT-X shows in ALL.TXT.  UTC needs
 * clockZeroUTC_hour set in the plan file; otherwise it shows "------".
 * In RX lines, SNR is the decoder's estimate, freq is the sync tone
 * frequency, and OK means the message is the one sent in that period.
 *
 * RESULT columns, per entry:
 *   decode%   good/sent*100
 *   SNRest    mean decoder SNR estimate, good decodes only
 *   DT, dF    mean DT (s) and frequency error (Hz, from f0 + offset)
 *   ms        mean decode() time per period
 *
 * Serial commands (Serial Monitor; type the command, then Enter):
 *   ?    Help, the test plan and the run status
 *   =    Zero the clock and start (or restart) the run from entry 1
 *   x    Stop the run (the clock and LED keep going)
 *   c    Print the clock: time since '=', UTC, and place in the period
 *   +    Step the clock 0.1 s later  (Tx later, WSJT-X DT goes up 0.1 s)
 *   -    Step the clock 0.1 s earlier (Tx earlier, WSJT-X DT goes down 0.1 s)
 *   s    Print the RESULT table so far
 *   l name  Load test plan file "name" from the SD card (l alone loads
 *        Q65Plan.txt).  Only when the run is not active.
 *   d    List the files on the SD card
 *   h    Go back to the compiled-in plan, Q65LoopbackPlan.h
 *   i    Print decoder information
 *   f    Print modulator and fading information
 *   p    Print the 6 kHz peak level at the demodulator
 *
 * Clock steps.  + and - move the whole INO clock (transmitter, decoder
 * and LED together) by 0.1 s against the PC, to test WSJT-X's tolerance
 * of clock error.  Our own decoder shares the clock, so its DT does not
 * change, except for the one period in progress when the step is made.
 * Each step prints a "# CLOCK" line with the total offset, which '='
 * sets back to 0.  Step only after '='.
 *
 * Plan files.  At power up the plan is the one compiled in from
 * Q65LoopbackPlan.h.  'l name' replaces it with a plan read from a text
 * file on the SD card, with no need to recompile.  The file is written
 * the same way as Q65LoopbackPlan.h, so entry lines can be copied either
 * way; see Q65Plan_example.txt in this folder.  A file with any error is
 * not used: the errors are listed with line numbers and the plan in use
 * stays.  Settings not in the file (seed, UTC, default call) take the
 * compiled-in values.
 * SD socket: on a Teensy 4.0 this is the Audio Adaptor socket (CS 10).
 * It shares pin 13 (SPI SCK) with the LED, so the LED flickers while the
 * card is read, then goes back to showing the clock.  On a Teensy 4.1 the
 * built-in socket is used.  See SD_CS_PIN.
 */

#include "Arduino.h"
#include "OpenAudio_ArduinoLibrary.h"
#include "AudioStream_F32.h"
#include <Audio.h>
#include <SD.h>

const float sample_rate_Hz = 48000.0f;
const int   audio_block_samples = 128;
AudioSettings_F32 audio_settings(sample_rate_Hz, audio_block_samples);

AudioSynthGaussian_F32       GaussianWhiteNoise1(audio_settings);
RadioQ65ModulatorFading_F32  Q65Mod1(audio_settings);
AudioMixer4_F32              mixer4_1(audio_settings);
RadioQ65Demodulator_F32      Q65Demod1(audio_settings);
AudioOutputI2S_F32           audioOutI2S1(audio_settings);
AudioConnection_F32          patchCord1(GaussianWhiteNoise1, 0, mixer4_1, 0);
AudioConnection_F32          patchCord2(Q65Mod1, 0, mixer4_1, 1);
AudioConnection_F32          patchCord3(mixer4_1, 0, Q65Demod1, 0);
AudioConnection_F32          patchCord4(mixer4_1, 0, audioOutI2S1, 0);
AudioConnection_F32          patchCord5(mixer4_1, 0, audioOutI2S1, 1);
AudioControlSGTL5000         sgtl5000_1;

// The decoder is not an audio class.  It reads the demodulator's ring buffer.
RadioQ65Decoder              Q65Dec(Q65Demod1.getRing());

// Noise standard deviation.  The SNR calculation uses this value.  Keep
// it at 0.15 or less to avoid clipping.
const float noiseSD = 0.1f;
const float snrMin_dB = -45.0f;
const float snrMax_dB =   0.0f;

// ---------------- Test plan ----------------
#define RANDOM_MESSAGE  NULL

struct Q65LoopTest {
   uint16_t    period_s;        // 15, 30, 60, 120 or 300
   char        submode;         // 'A' to 'E'
   uint16_t    nTx;             // Number of transmissions
   bool        everyPeriod;     // false = even periods only
   const char* message;         // Fixed message, or RANDOM_MESSAGE
   float       f0_Hz;           // Sync tone frequency, also Rx frequency
   float       snr_dB;          // SNR in 2500 Hz
   float       spread_Hz;       // Doppler spread, 0 = no fading
   uint16_t    shape;           // Q65_SPREAD_GAUSS or Q65_SPREAD_LORENTZ
   float       ricianK;         // 0 = Rayleigh
   float       offset_Hz;       // Doppler offset
   float       drift_HzPerSec;  // Doppler drift
   uint8_t     maxAP;           // Receiver: 0 to 3
   bool        listDecode;      // Receiver: list decoding
   bool        averaging;       // Receiver: averaging
   float       fTol_Hz;         // Receiver: Rx tolerance
   };

// The compiled-in plan.  Q65LoopbackPlan.h is written with the names
// testPlan, clockZeroUTC_hour ... as in Q65StatisticsPlan.h.  Here they
// are renamed while it is included, so that the same names can be used
// below for the plan in use, which can also come from an SD card file.
#define testPlan           inclPlan
#define clockZeroUTC_hour  inclUTC_hour
#define clockZeroUTC_min   inclUTC_min
#define randomSeedQ65      inclSeed
#define defaultMyCall      inclMyCall
#include "Q65LoopbackPlan.h"
#undef testPlan
#undef clockZeroUTC_hour
#undef clockZeroUTC_min
#undef randomSeedQ65
#undef defaultMyCall

#define MAX_ENTRIES 100
const int nIncl = sizeof(inclPlan)/sizeof(inclPlan[0]);

// The plan in use: the compiled-in one, or one read from the SD card
Q65LoopTest* testPlan = inclPlan;
int      nEntries = nIncl;
int      clockZeroUTC_hour = inclUTC_hour;
int      clockZeroUTC_min  = inclUTC_min;
uint32_t randomSeedQ65 = inclSeed;
char     defaultMyCall[12];
char     planSource[48] = "Q65LoopbackPlan.h (compiled in)";
bool     planOK = false;

// SD card plans.  Two buffers, so a file with errors does not destroy
// the plan in use.  Messages are kept here; message points into it.
Q65LoopTest sdPlan[2][MAX_ENTRIES];
char        sdMsg[2][MAX_ENTRIES][38];
int         sdBuf = 0;               // Buffer the next file goes into

// SD card.  The Audio Adaptor socket uses chip select 10 and SPI, whose
// SCK is pin 13, the LED.  The Teensy 4.1 built-in socket does not.
// Change SD_CS_PIN to 10 to use the Audio Adaptor socket on a 4.1.
#if defined(ARDUINO_TEENSY41)
#define SD_CS_PIN  BUILTIN_SDCARD
#else
#define SD_CS_PIN  10
#endif
const char* defaultPlanFile = "Q65Plan.txt";

// Results, one per entry
struct EntryResult {
   uint16_t nSent, nGood, nMiss, nFalse, nLate, nDecodes;
   float    sumSnr, sumDt, sumDf;
   uint32_t sumMs;
   bool     done;
   };
EntryResult res[MAX_ENTRIES];

// ---------------- Run state ----------------
bool     runActive = false;
int      entryNum = 0;
bool     entryApplied = false;
bool     clockSet = false;       // '=' has been pressed
uint32_t runStart_ms = 0;        // millis() at '=', the clock zero
int32_t  clockOffset_ms = 0;     // Total of the + and - clock steps
int      ledEntry = 0;           // Entry whose period the LED shows
int32_t  firstPeriod = 0;        // First period of this entry, from '='
int32_t  lastPeriodSeen = -1;    // Last period boundary handled
int32_t  rxPeriodNum = -1;       // Period being received, -1 if none
int32_t  lastTxPeriod = -1;
uint16_t txDone = 0;
char     txMessage[38];
// What was sent in each period, indexed by period number & 3
char     sentMsg[4][38];
int32_t  sentPeriod[4];

q65Result results[10];

// ---------------- Random messages (as Q65TransmitStatistics) ----------------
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

// ---------------- Helpers ----------------

// Copy _in to _out with leading, trailing and repeated spaces removed
void squeeze(const char* _in, char* _out) {
   int j = 0;
   for(int i=0; _in[i] && j<37; i++)
      if(_in[i] != ' ' || (j > 0 && _out[j-1] != ' '))
         _out[j++] = _in[i];
   while(j > 0 && _out[j-1] == ' ')  j--;
   _out[j] = 0;
   }

bool sameMsg(const char* _a, const char* _b) {
   char sa[38], sb[38];
   squeeze(_a, sa);  squeeze(_b, sb);
   return strcmp(sa, sb) == 0;
   }

// Give the decoder the calls of the message being sent, for AP and list
// decoding: "CALL1 CALL2 [GRID]" sets My Call = CALL1, DX Call = CALL2.
// "CQ CALL2 GRID" sets DX Call = CALL2 and leaves My Call at defaultMyCall.
void setDecoderCalls(const char* _msg) {
   char buf[38], *tok[3] = {NULL, NULL, NULL};
   squeeze(_msg, buf);
   int n = 0;
   for(char* p = strtok(buf, " "); p && n < 3; p = strtok(NULL, " "))
      tok[n++] = p;
   if(n < 2)  return;
   Q65Dec.setMyCall(strcmp(tok[0], "CQ") == 0 ? defaultMyCall : tok[0]);
   Q65Dec.setDxCall(tok[1]);
   if(n == 3 && strlen(tok[2]) == 4 && isalpha(tok[2][0]) && isalpha(tok[2][1])
         && isdigit(tok[2][2]) && isdigit(tok[2][3]) && strcmp(tok[2], "RR73") != 0)
      Q65Dec.setDxGrid(tok[2]);
   }

// Set the signal amplitude for the SNR in a 2500 Hz bandwidth
void setSNR(float _snr_dB) {
   if(_snr_dB < snrMin_dB) _snr_dB = snrMin_dB;
   if(_snr_dB > snrMax_dB) _snr_dB = snrMax_dB;
   float snrRatio = powf(10.0f, 0.1f*_snr_dB);
   Q65Mod1.amplitude(noiseSD*sqrtf(10000.0f*snrRatio/sample_rate_Hz));
   }

// hh:mm:ss of _s seconds, into _str[12]
void hms(uint32_t _s, char* _str) {
   snprintf(_str, 12, "%02lu:%02lu:%02lu", (unsigned long)((_s/3600)%100),
           (unsigned long)((_s/60)%60), (unsigned long)(_s%60));
   }

// UTC hhmmss for _s seconds after '=', into _str[8].  "------" if not set.
void utcString(uint32_t _s, char* _str) {
   if(clockZeroUTC_hour < 0)
      {
      strcpy(_str, "------");
      return;
      }
   uint32_t u = (3600UL*clockZeroUTC_hour + 60UL*clockZeroUTC_min + _s) % 86400UL;
   snprintf(_str, 8, "%02lu%02lu%02lu", (unsigned long)(u/3600),
            (unsigned long)((u/60)%60), (unsigned long)(u%60));
   }

uint32_t entryTime_s(int _e) {
   return (uint32_t)testPlan[_e].nTx * testPlan[_e].period_s
          * (testPlan[_e].everyPeriod ? 1 : 2);
   }

// ---------------- Entry setup ----------------

// Load the settings of entry _e into the modulator and decoder, and find
// its first period.  Returns false if any setting is refused.
bool applyEntry(int _e) {
   const Q65LoopTest* t = &testPlan[_e];
   bool ok = true;
   Q65Mod1.cancelTransmit();
   Q65Dec.cancelPeriod();
   ok &= Q65Mod1.setPeriod(t->period_s);
   ok &= Q65Mod1.setSubmode(t->submode);
   ok &= Q65Mod1.setDopplerSpread_Hz(t->spread_Hz);
   ok &= Q65Mod1.setSpreadShape(t->shape);
   Q65Mod1.setSyncFrequency(t->f0_Hz);
   Q65Mod1.setRicianK(t->ricianK);
   Q65Mod1.setDopplerOffset_Hz(t->offset_Hz);
   Q65Mod1.setDopplerRate_HzPerSec(t->drift_HzPerSec);
   setSNR(t->snr_dB);

   // 120 and 300 s symbols are long, so allow a larger ring buffer
   ok &= Q65Demod1.begin(t->period_s >= 120 ? 65536 : 32768);
   ok &= Q65Dec.setMode(t->period_s, t->submode);
   float tol = t->fTol_Hz;
   if(tol < 10.0f)  tol = 10.0f;
   if(tol > 400.0f) tol = 400.0f;
   Q65Dec.setRxFrequency(t->f0_Hz, tol);
   Q65Dec.setMaxAP(t->maxAP);
   Q65Dec.enableListDecoding(t->listDecode);
   Q65Dec.enableAveraging(t->averaging);
   Q65Dec.clearAverage();
   Q65Dec.setMyCall(defaultMyCall);
   if(t->message != RANDOM_MESSAGE)
      setDecoderCalls(t->message);

   memset(&res[_e], 0, sizeof(EntryResult));
   txDone = 0;
   lastTxPeriod = -1;
   lastPeriodSeen = -1;
   rxPeriodNum = -1;
   for(int i=0; i<4; i++)  sentPeriod[i] = -1;

   // First period at or after now (allowing 100 ms to get going), even
   // if this entry transmits in even periods only.
   uint32_t per_ms = 1000UL*t->period_s;
   uint32_t now_ms = millis() - runStart_ms + 100;
   firstPeriod = (now_ms + per_ms - 1)/per_ms;
   if(!t->everyPeriod && (firstPeriod & 1))  firstPeriod++;
   lastPeriodSeen = firstPeriod - 1;
   return ok;
   }

// ---------------- Plan checking and printing ----------------

bool validPeriod(uint16_t _p) {
   return _p==15 || _p==30 || _p==60 || _p==120 || _p==300;
   }

// Check the entries of a plan.  Returns true if all are OK.
bool checkPlan(const Q65LoopTest* _plan, int _n) {
   bool ok = true;
   if(_n > MAX_ENTRIES)
      {
      Serial.printf("PLAN ERROR: %d entries, the limit is %d\n", _n, MAX_ENTRIES);
      return false;
      }
   for(int e=0; e<_n; e++)
      {
      const Q65LoopTest* t = &_plan[e];
      if(!validPeriod(t->period_s))
         { Serial.printf("PLAN ERROR entry %d: period %d s\n", e+1, t->period_s);  ok = false; }
      if(t->submode < 'A' || t->submode > 'E')
         { Serial.printf("PLAN ERROR entry %d: submode %c, use 'A' to 'E'\n", e+1, t->submode);  ok = false; }
      if(t->nTx < 1)
         { Serial.printf("PLAN ERROR entry %d: nTx must be 1 or more\n", e+1);  ok = false; }
      if(t->snr_dB < snrMin_dB || t->snr_dB > snrMax_dB)
         { Serial.printf("PLAN ERROR entry %d: SNR %.1f dB, range is %.0f to %.0f\n",
              e+1, t->snr_dB, snrMin_dB, snrMax_dB);  ok = false; }
      if(t->spread_Hz < 0.0f || t->spread_Hz > 50.0f)
         { Serial.printf("PLAN ERROR entry %d: spread %.2f Hz, range is 0 to 50\n", e+1, t->spread_Hz);  ok = false; }
      if(t->shape > 1)
         { Serial.printf("PLAN ERROR entry %d: shape\n", e+1);  ok = false; }
      if(t->ricianK < 0.0f)
         { Serial.printf("PLAN ERROR entry %d: Rician K must be 0 or more\n", e+1);  ok = false; }
      if(t->message != RANDOM_MESSAGE && strlen(t->message) > 37)
         { Serial.printf("PLAN ERROR entry %d: message too long\n", e+1);  ok = false; }
      if(t->maxAP > 3)
         { Serial.printf("PLAN ERROR entry %d: maxAP %d, range is 0 to 3\n", e+1, t->maxAP);  ok = false; }
      if(t->fTol_Hz < 10.0f || t->fTol_Hz > 400.0f)
         { Serial.printf("PLAN ERROR entry %d: fTol %.0f Hz, range is 10 to 400\n", e+1, t->fTol_Hz);  ok = false; }
      }
   return ok;
   }

void printEntry(int _e) {
   const Q65LoopTest* t = &testPlan[_e];
   char tm[12];
   hms(entryTime_s(_e), tm);
   Serial.printf("# ENTRY %d  about %s  Q65-%d%c  nTx %d  %s  msg %s\n",
      _e+1, tm, t->period_s, t->submode, t->nTx,
      t->everyPeriod ? "every period" : "even periods",
      t->message == RANDOM_MESSAGE ? "RANDOM" : t->message);
   Serial.printf("#   f0 %.1f Hz  SNR %.1f dB  spread %.2f Hz %s  K %.2f  offset %.2f Hz  drift %.3f Hz/s\n",
      t->f0_Hz, t->snr_dB, t->spread_Hz,
      t->shape == Q65_SPREAD_GAUSS ? "Gaussian" : "Lorentzian",
      t->ricianK, t->offset_Hz, t->drift_HzPerSec);
   Serial.printf("#   Rx: maxAP %d  list %s  averaging %s  fTol %.0f Hz\n",
      t->maxAP, t->listDecode ? "on" : "off", t->averaging ? "on" : "off", t->fTol_Hz);
   }

// The plan as a table, one line per entry
void printPlan(void) {
   uint32_t total = 0;
   char tm[12], mode[12];
   Serial.printf("# ------------------------------ Test plan: %d entries "
                 "------------------------------\n", nEntries);
   Serial.printf("#   From %s\n", planSource);
   Serial.printf("# %3s  %-8s %4s  %-5s  %-22s %6s %6s %6s  %-5s %4s %6s %6s  %2s  %-4s %-3s %4s  %8s\n",
      "#", "Mode", "nTx", "Tx", "Message", "f0", "SNR", "Spread", "Shape",
      "K", "Offset", "Drift", "AP", "List", "Avg", "fTol", "Time");
   for(int e=0; e<nEntries; e++)
      {
      const Q65LoopTest* t = &testPlan[e];
      snprintf(mode, sizeof(mode), "Q65-%d%c", t->period_s, t->submode);
      hms(entryTime_s(e), tm);
      total += entryTime_s(e);
      Serial.printf("# %3d  %-8s %4d  %-5s  %-22.22s %6.0f %6.1f %6.2f  %-5s %4.1f %6.1f %6.2f  %2d  %-4s %-3s %4.0f  %8s\n",
         e+1, mode, t->nTx, t->everyPeriod ? "every" : "even",
         t->message == RANDOM_MESSAGE ? "RANDOM" : t->message,
         t->f0_Hz, t->snr_dB, t->spread_Hz,
         t->shape == Q65_SPREAD_GAUSS ? "Gauss" : "Lor",
         t->ricianK, t->offset_Hz, t->drift_HzPerSec, t->maxAP,
         t->listDecode ? "on" : "off", t->averaging ? "on" : "off",
         t->fTol_Hz, tm);
      }
   hms(total, tm);
   Serial.printf("#   Estimated run time %s (more if periods are skipped)\n", tm);
   Serial.printf("#   Random seed %lu   Default My Call %s   ",
      (unsigned long)randomSeedQ65, defaultMyCall);
   if(clockZeroUTC_hour < 0)
      Serial.println("UTC not set (clockZeroUTC_hour = -1)");
   else
      Serial.printf("'=' is pressed at %02d:%02d UTC\n", clockZeroUTC_hour, clockZeroUTC_min);
   }

void printResultHeader(void) {
   Serial.println("#RESULT\tentry\tmode\tmsg\tf0\tSNR\tspread\tshape\tK\toffset\tdrift"
                  "\tAP\tlist\tavg\tfTol\tsent\tgood\tmiss\tfalse\tlate\tdecode%"
                  "\tSNRest\tDT\tdF\tms");
   }

void printResult(int _e) {
   const Q65LoopTest* t = &testPlan[_e];
   const EntryResult* r = &res[_e];
   float pct  = r->nSent ? 100.0f*r->nGood/r->nSent : 0.0f;
   float g    = r->nGood ? (float)r->nGood : 1.0f;
   float msAv = r->nDecodes ? (float)r->sumMs/r->nDecodes : 0.0f;
   Serial.printf("RESULT\t%d\tQ65-%d%c\t%s\t%.1f\t%.1f\t%.2f\t%s\t%.2f\t%.2f\t%.3f"
                 "\t%d\t%d\t%d\t%.0f\t%d\t%d\t%d\t%d\t%d\t%.1f",
      _e+1, t->period_s, t->submode,
      t->message == RANDOM_MESSAGE ? "RANDOM" : "FIXED",
      t->f0_Hz, t->snr_dB, t->spread_Hz,
      t->shape == Q65_SPREAD_GAUSS ? "G" : "L",
      t->ricianK, t->offset_Hz, t->drift_HzPerSec,
      t->maxAP, t->listDecode ? 1 : 0, t->averaging ? 1 : 0, t->fTol_Hz,
      r->nSent, r->nGood, r->nMiss, r->nFalse, r->nLate, pct);
   if(r->nGood)
      Serial.printf("\t%.1f\t%.2f\t%.1f", r->sumSnr/g, r->sumDt/g, r->sumDf/g);
   else
      Serial.print("\t-\t-\t-");
   Serial.printf("\t%.0f\n", msAv);
   }

void printSummary(void) {
   Serial.println("# SUMMARY");
   printResultHeader();
   for(int e=0; e<nEntries; e++)
      if(res[e].done)  printResult(e);
   }

// Time since '=', UTC, and the place in the LED's T/R period
void printClock(void) {
   if(!clockSet)
      {
      Serial.println("#   Clock not set.  Press = at the top of a UTC minute");
      Serial.println("#   that is a multiple of 10 (hh:00, hh:10 ...).");
      return;
      }
   uint32_t t_ms = millis() - runStart_ms;
   uint32_t per_ms = 1000UL*testPlan[ledEntry].period_s;
   int32_t  p = t_ms/per_ms;
   char tm[12], utc[8];
   hms(t_ms/1000, tm);
   utcString(t_ms/1000, utc);
   Serial.printf("#   Clock +%s  UTC %s  period %ld (%s, LED %s)  %.1f of %d s  offset %+.1f s\n",
      tm, utc, (long)p, (p & 1) ? "odd" : "even", (p & 1) ? "off" : "on",
      0.001f*(t_ms % per_ms), testPlan[ledEntry].period_s, 0.001f*clockOffset_ms);
   }

// Step the clock by _ms (+100 = later, -100 = earlier).  Moving the zero
// later makes every period start later.
void stepClock(int32_t _ms) {
   if(!clockSet)
      {
      Serial.println("# Clock not set, press = first");
      return;
      }
   if(_ms > 0 && (millis() - runStart_ms) < 1000)   // Would go below 0
      {
      Serial.println("# Too soon after =, try again in a second");
      return;
      }
   runStart_ms += _ms;
   clockOffset_ms += _ms;
   char tm[12];
   hms((millis() - runStart_ms)/1000, tm);
   Serial.printf("# CLOCK\tstep %+.1f s\toffset %+.1f s\tat +%s\n",
      0.001f*_ms, 0.001f*clockOffset_ms, tm);
   }

void printStatus(void) {
   Serial.println("# ------------------------------ Status "
                  "------------------------------");
   if(!planOK)
      Serial.println("#   Plan has errors.  Fix Q65LoopbackPlan.h, or load a file with l");
   else if(runActive)
      Serial.printf("#   Running entry %d of %d, %d of %d sent\n",
         entryNum+1, nEntries, txDone, testPlan[entryNum].nTx);
   else if(clockSet)
      Serial.println("#   Run not active.  = zeroes the clock and starts again.");
   else
      Serial.println("#   Idle, waiting for =");
   printClock();
   }

void printHelp(void) {
   Serial.println("# ------------------------------ Commands "
                  "------------------------------");
   Serial.println("#   Type the command, then press Enter.");
   Serial.println("#     ?   This help, the test plan and the status");
   Serial.println("#     =   Zero the clock and start (or restart) the run from");
   Serial.println("#         entry 1.  Press at the top of a UTC minute that is a");
   Serial.println("#         multiple of 10 (hh:00, hh:10 ...) to match WSJT-X.");
   Serial.println("#     x   Stop the run (the clock and LED keep going)");
   Serial.println("#     c   Print the clock");
   Serial.println("#     +   Step the clock 0.1 s later   (WSJT-X DT up 0.1 s)");
   Serial.println("#     -   Step the clock 0.1 s earlier (WSJT-X DT down 0.1 s)");
   Serial.println("#     s   Print the RESULT table so far");
   Serial.println("#     l name  Load plan file \"name\" from the SD card, for");
   Serial.println("#         example  l sweep1.txt   (l alone loads Q65Plan.txt)");
   Serial.println("#     d   List the files on the SD card");
   Serial.println("#     h   Use the compiled-in plan, Q65LoopbackPlan.h");
   Serial.println("#         (l, d and h only when the run is not active)");
   Serial.println("#     i   Decoder information");
   Serial.println("#     f   Modulator and fading information");
   Serial.println("#     p   Peak level at the demodulator");
   Serial.println("#   LED: short flashes = clock not set.  Then ON for even");
   Serial.println("#   T/R periods and OFF for odd ones.");
   printPlan();
   printStatus();
   }

// LED on pin 13 shows the clock.  See the notes at the top.
void updateLED(void) {
   bool on;
   if(!clockSet)
      on = (millis() % 500) < 60;                // Short flash, 2 per second
   else
      {
      uint32_t per_ms = 1000UL*testPlan[ledEntry].period_s;
      on = (((millis() - runStart_ms)/per_ms) & 1) == 0;   // Even period
      }
   digitalWriteFast(LED_BUILTIN, on ? HIGH : LOW);
   }

void startRun(void) {
   rngState = (randomSeedQ65 == 0) ? 1 : randomSeedQ65;
   Q65Mod1.setSeed(randomSeedQ65);
   for(int e=0; e<nEntries; e++)
      res[e].done = false;
   entryNum = 0;
   ledEntry = 0;
   entryApplied = false;
   runActive = true;
   clockSet = true;
   runStart_ms = millis();
   clockOffset_ms = 0;
   Serial.println("# Clock zeroed, RUN START");
   printResultHeader();
   }

void stopRun(const char* _why) {
   Q65Mod1.cancelTransmit();
   Q65Dec.cancelPeriod();
   runActive = false;
   Serial.println(_why);
   }

// ---------------- Plan files on the SD card ----------------
// The file format is the same text as Q65LoopbackPlan.h, so lines can be
// copied between the two.  See Q65Plan_example.txt.  In short:
//   - // and /* */ comments, and blank lines, are ignored.  So are the
//     "Q65LoopTest testPlan[] = {" and "};" lines, if copied from the .h.
//   - Settings:  name = value  with an optional "const <type>" in front
//     and ";" after:  clockZeroUTC_hour, clockZeroUTC_min, randomSeedQ65,
//     defaultMyCall.  Any not in the file keep the compiled-in values.
//   - Entries:  { 16 values separated by commas },  exactly as in the .h.

// Start the SD card.  Each use starts it again, so a card can be put in
// or changed at any time.  Afterwards pin 13 goes back to the LED.
bool sdStart(void) {
   bool ok = SD.begin(SD_CS_PIN);
   if(!ok)
      Serial.println("# SD card not found");
   return ok;
   }

void sdDone(void) {
   if(SD_CS_PIN != BUILTIN_SDCARD)
      pinMode(LED_BUILTIN, OUTPUT);   // Pin 13 was SPI SCK
   }

// List the files in the root directory of the SD card
void listFiles(void) {
   if(sdStart())
      {
      File root = SD.open("/");
      Serial.println("# Files on the SD card:");
      while(true)
         {
         File f = root.openNextFile();
         if(!f)  break;
         if(!f.isDirectory())
            Serial.printf("#   %-32s %8lu bytes\n", f.name(), (unsigned long)f.size());
         f.close();
         }
      root.close();
      }
   sdDone();
   }

// Remove leading and trailing spaces and tabs, in place.  Returns _s.
char* trim(char* _s) {
   while(*_s == ' ' || *_s == '\t')  _s++;
   char* e = _s + strlen(_s);
   while(e > _s && (e[-1] == ' ' || e[-1] == '\t' || e[-1] == '\r' || e[-1] == '\n'))
      *--e = 0;
   return _s;
   }

// Remove one pair of matching quotes ("" or ''), in place
char* unquote(char* _s) {
   int n = strlen(_s);
   if(n >= 2 && (_s[0] == '"' || _s[0] == '\'') && _s[n-1] == _s[0])
      {
      _s[n-1] = 0;
      return _s + 1;
      }
   return _s;
   }

bool parseLong(char* _s, long* _v) {
   char* end;
   _s = trim(_s);
   *_v = strtol(_s, &end, 10);
   return end != _s && *trim(end) == 0;
   }

bool parseFloat(char* _s, float* _v) {
   char* end;
   _s = trim(_s);
   *_v = strtof(_s, &end);
   if(end == _s)  return false;
   if(*end == 'f' || *end == 'F')  end++;     // 1000.0f is OK
   return *trim(end) == 0;
   }

bool parseBool(char* _s, bool* _v) {
   _s = trim(_s);
   if(!strcmp(_s, "true")  || !strcmp(_s, "1"))  { *_v = true;   return true; }
   if(!strcmp(_s, "false") || !strcmp(_s, "0"))  { *_v = false;  return true; }
   return false;
   }

// One entry line, "{ ... }," into _t.  The message goes into _msg.
// Returns NULL if OK, or the name of the field that is wrong.
const char* parseEntry(char* _line, Q65LoopTest* _t, char* _msg) {
   char* p = strchr(_line, '{') + 1;
   char* close = strrchr(p, '}');
   if(close == NULL)  return "closing }";
   *close = 0;
   // Split at commas that are not inside quotes
   char* f[17];
   int n = 0;
   bool inQ = false;
   f[n++] = p;
   for(char* q = p; *q; q++)
      {
      if(*q == '"')  inQ = !inQ;
      else if(*q == ',' && !inQ)
         {
         *q = 0;
         if(n >= 17)  return "too many values (16 needed)";
         f[n++] = q + 1;
         }
      }
   if(n == 17 && *trim(f[16]) == 0)  n = 16;    // Trailing comma
   if(n != 16)  return "number of values (16 needed)";

   long v;  float x;  char* s;
   if(!parseLong(f[0], &v))   return "period_s";
   _t->period_s = v;
   s = unquote(trim(f[1]));
   if(strlen(s) != 1)         return "submode";
   _t->submode = toupper(s[0]);
   if(!parseLong(f[2], &v) || v < 1 || v > 65535)  return "nTx";
   _t->nTx = v;
   if(!parseBool(f[3], &_t->everyPeriod))  return "everyPeriod";
   s = trim(f[4]);
   if(!strcmp(s, "RANDOM_MESSAGE") || !strcmp(s, "RANDOM") || !strcmp(s, "NULL"))
      _t->message = RANDOM_MESSAGE;
   else
      {
      if(s[0] != '"')         return "message (put it in \"quotes\")";
      s = unquote(s);
      if(strlen(s) < 1 || strlen(s) > 37)  return "message length";
      strcpy(_msg, s);
      _t->message = _msg;
      }
   if(!parseFloat(f[5], &_t->f0_Hz))      return "f0_Hz";
   if(!parseFloat(f[6], &_t->snr_dB))     return "snr_dB";
   if(!parseFloat(f[7], &_t->spread_Hz))  return "spread_Hz";
   s = trim(f[8]);
   if(!strcmp(s, "Q65_SPREAD_GAUSS") || !strcmp(s, "GAUSS") || !strcmp(s, "0"))
      _t->shape = Q65_SPREAD_GAUSS;
   else if(!strcmp(s, "Q65_SPREAD_LORENTZ") || !strcmp(s, "LORENTZ") || !strcmp(s, "1"))
      _t->shape = Q65_SPREAD_LORENTZ;
   else                       return "shape";
   if(!parseFloat(f[9],  &_t->ricianK))         return "ricianK";
   if(!parseFloat(f[10], &_t->offset_Hz))       return "offset_Hz";
   if(!parseFloat(f[11], &_t->drift_HzPerSec))  return "drift_HzPerSec";
   if(!parseLong(f[12], &v) || v < 0 || v > 3)  return "maxAP";
   _t->maxAP = v;
   if(!parseBool(f[13], &_t->listDecode))  return "listDecode";
   if(!parseBool(f[14], &_t->averaging))   return "averaging";
   if(!parseFloat(f[15], &x))              return "fTol_Hz";
   _t->fTol_Hz = x;
   return NULL;
   }

// Read plan file _name from the SD card.  If it reads and checks with no
// errors, it becomes the plan in use.  Otherwise the plan in use is kept.
bool loadPlanFile(const char* _name) {
   if(!sdStart())  { sdDone();  return false; }
   File file = SD.open(_name);
   if(!file)
      {
      Serial.printf("# Can't open %s on the SD card (d lists the files)\n", _name);
      sdDone();
      return false;
      }
   Q65LoopTest* plan = sdPlan[sdBuf];
   int  n = 0, lineNum = 0, errors = 0;
   bool inBlock = false;           // Inside a /* */ comment
   // Settings start from the compiled-in values
   int  utcH = inclUTC_hour, utcM = inclUTC_min;
   long seed = inclSeed;
   char myCall[12];
   strncpy(myCall, inclMyCall, 11);  myCall[11] = 0;
   char line[256];

   while(file.available())
      {
      // Read one line
      int k = 0;
      while(file.available())
         {
         char c = file.read();
         if(c == '\n')  break;
         if(k < (int)sizeof(line) - 1)  line[k++] = c;
         }
      line[k] = 0;
      lineNum++;

      // Remove comments.  "//" and "/*" inside quotes are kept.
      char* w = line;              // Write position
      bool inQ = false;
      for(char* r = line; *r; r++)
         {
         if(inBlock)
            {
            if(r[0] == '*' && r[1] == '/')  { inBlock = false;  r++; }
            continue;
            }
         if(*r == '"')  inQ = !inQ;
         if(!inQ && r[0] == '/' && r[1] == '/')  break;
         if(!inQ && r[0] == '/' && r[1] == '*')  { inBlock = true;  r++;  continue; }
         *w++ = *r;
         }
      *w = 0;
      char* s = trim(line);
      if(*s == 0)  continue;

      const char* err = NULL;
      if(*s == '{')                                   // An entry
         {
         if(n >= MAX_ENTRIES)
            err = "too many entries";
         else
            {
            err = parseEntry(s, &plan[n], sdMsg[sdBuf][n]);
            if(err == NULL)  n++;
            }
         }
      else if(*s == '}')                              // End of the array
         continue;
      else if(strchr(s, '=') != NULL)                 // A setting
         {
         char* eq = strchr(s, '=');
         *eq = 0;
         char* val = trim(eq + 1);
         char* semi = strchr(val, ';');
         if(semi)  *semi = 0;
         val = unquote(trim(val));
         // The name is the last word before '='
         char* nm = trim(s);
         char* sp = strrchr(nm, ' ');
         if(sp)  nm = sp + 1;
         long v;
         if(strstr(nm, "testPlan") == nm)  continue;   // "... testPlan[] = {"
         else if(!strcmp(nm, "clockZeroUTC_hour"))
            { if(parseLong(val, &v) && v >= -1 && v <= 23)  utcH = v;  else err = "clockZeroUTC_hour, -1 to 23"; }
         else if(!strcmp(nm, "clockZeroUTC_min"))
            { if(parseLong(val, &v) && v >= 0 && v <= 59)   utcM = v;  else err = "clockZeroUTC_min, 0 to 59"; }
         else if(!strcmp(nm, "randomSeedQ65"))
            { if(parseLong(val, &v))  seed = v;  else err = "randomSeedQ65"; }
         else if(!strcmp(nm, "defaultMyCall"))
            { if(strlen(val) >= 3 && strlen(val) <= 11)  strcpy(myCall, val);  else err = "defaultMyCall"; }
         else
            err = "unknown setting name";
         }
      else
         err = "line not understood";

      if(err)
         {
         Serial.printf("# FILE ERROR %s line %d: %s\n", _name, lineNum, err);
         errors++;
         }
      }
   file.close();
   sdDone();

   if(errors == 0 && n == 0)
      {
      Serial.printf("# FILE ERROR %s: no entries\n", _name);
      errors++;
      }
   if(errors == 0 && !checkPlan(plan, n))
      errors++;
   if(errors)
      {
      Serial.printf("# %s not loaded.  The plan in use is unchanged (%s).\n", _name, planSource);
      return false;
      }

   // Use it
   testPlan = plan;
   nEntries = n;
   clockZeroUTC_hour = utcH;
   clockZeroUTC_min  = utcM;
   randomSeedQ65 = (uint32_t)seed;
   strcpy(defaultMyCall, myCall);
   snprintf(planSource, sizeof(planSource), "SD card %s", _name);
   sdBuf ^= 1;                     // Next file goes in the other buffer
   planOK = true;
   for(int e=0; e<MAX_ENTRIES; e++)  res[e].done = false;
   ledEntry = 0;
   Serial.printf("# PLAN LOADED from %s, %d entries\n", planSource, n);
   printPlan();
   return true;
   }

// Go back to the plan compiled in from Q65LoopbackPlan.h
void useIncludedPlan(void) {
   testPlan = inclPlan;
   nEntries = nIncl;
   clockZeroUTC_hour = inclUTC_hour;
   clockZeroUTC_min  = inclUTC_min;
   randomSeedQ65 = inclSeed;
   strncpy(defaultMyCall, inclMyCall, 11);  defaultMyCall[11] = 0;
   strcpy(planSource, "Q65LoopbackPlan.h (compiled in)");
   planOK = checkPlan(testPlan, nEntries);
   for(int e=0; e<MAX_ENTRIES; e++)  res[e].done = false;
   ledEntry = 0;
   Serial.println("# PLAN: compiled-in Q65LoopbackPlan.h");
   printPlan();
   }

// Read the rest of a command line (after the command letter) into _s
void readArg(char* _s, int _len) {
   int k = 0;
   uint32_t t0 = millis();
   while(millis() - t0 < 200)      // The line arrives all at once
      {
      if(!Serial.available())  continue;
      char c = Serial.read();
      if(c == '\n' || c == '\r')  break;
      if(k < _len - 1)  _s[k++] = c;
      t0 = millis();
      }
   _s[k] = 0;
   char* t = trim(_s);
   memmove(_s, t, strlen(t) + 1);
   }

// ---------------- Setup and loop ----------------

void setup(void) {
   pinMode(LED_BUILTIN, OUTPUT);
   Serial.begin(9600);
   // Wait up to 5 s for the Serial Monitor, so the plan printout is seen
   while(!Serial && millis() < 5000) ;
   delay(100);
   Serial.println("# Q65Loopback.ino  TEST ONLY");
   AudioMemory_F32(30, audio_settings);
   AudioMemory(10);
   sgtl5000_1.enable();
   sgtl5000_1.volume(0.5f);

   mixer4_1.gain(0, 1.0f);    // Noise
   mixer4_1.gain(1, 1.0f);    // Q65 signal
   GaussianWhiteNoise1.amplitude(noiseSD);
   Q65Mod1.setRampTime_ms(20.0f);
   Q65Dec.setDtRange(-1.0f, 1.0f);

   strncpy(defaultMyCall, inclMyCall, 11);  defaultMyCall[11] = 0;
   planOK = checkPlan(testPlan, nEntries);
   if(Q65Dec.psramPresent())
      Serial.println("# PSRAM present");
   printHelp();                  // Idle until '='
   }

void loop(void) {
   updateLED();
   if(Serial.available())
      {
      char c = Serial.read();
      if(c == '?')        printHelp();
      else if(c == 'c')   printClock();
      else if(c == '+')   stepClock(100);
      else if(c == '-')   stepClock(-100);
      else if(c == '=')   { if(planOK) { Q65Mod1.cancelTransmit(); startRun(); }
                            else Serial.println("Plan has errors, not started"); }
      else if(c == 'x')   { if(runActive) stopRun("# RUN STOPPED"); }
      else if(c == 's')   printSummary();
      else if(c == 'l' || c == 'L' || c == 'd' || c == 'h')
         {
         char arg[40];
         readArg(arg, sizeof(arg));
         if(runActive)
            Serial.println("# Stop the run first (x)");
         else if(c == 'd')
            listFiles();
         else if(c == 'h')
            useIncludedPlan();
         else
            loadPlanFile(arg[0] ? arg : defaultPlanFile);
         }
      else if(c == 'i')   Q65Dec.printInfo();
      else if(c == 'f')   { Q65Mod1.printQ65TransmitInfo();  Q65Mod1.printQ65FadingInfo(); }
      else if(c == 'p')   { Serial.print("Peak: ");  Serial.println(Q65Demod1.getPeak(), 4); }
      }

   if(!runActive)  return;

   const Q65LoopTest* t = &testPlan[entryNum];
   EntryResult* r = &res[entryNum];

   if(!entryApplied)
      {
      if(!applyEntry(entryNum))
         {
         Serial.printf("# ERROR: entry %d settings refused\n", entryNum+1);
         stopRun("# RUN STOPPED");
         return;
         }
      entryApplied = true;
      ledEntry = entryNum;
      printEntry(entryNum);
      }

   uint32_t t_ms = millis() - runStart_ms;
   uint32_t period_ms = 1000UL*t->period_s;
   int32_t  periodNum = t_ms/period_ms;
   uint32_t intoPeriod_ms = t_ms % period_ms;
   bool     moreTx = txDone < t->nTx;

   // Receive: start the decoder at the top of each period, from this
   // entry's first period, while there is more to send.  Skip the period
   // if the last decode is not done or the boundary was noticed late (a
   // long decode() call).
   if(periodNum > lastPeriodSeen)
      {
      lastPeriodSeen = periodNum;
      if(moreTx)
         {
         if(rxPeriodNum < 0 && intoPeriod_ms < 200)
            {
            Q65Dec.startPeriod(periodNum & 1);
            rxPeriodNum = periodNum;
            }
         else
            {
            r->nLate++;
            Serial.printf("# LATE\t%d\t%ld\tperiod skipped\n", entryNum+1, (long)periodNum);
            }
         }
      }

   // Transmit: getTxDelay_ms() into a period being received
   if(moreTx && rxPeriodNum == periodNum && periodNum != lastTxPeriod
         && (t->everyPeriod || (periodNum & 1) == 0)
         && intoPeriod_ms >= Q65Mod1.getTxDelay_ms()
         && intoPeriod_ms <  Q65Mod1.getTxDelay_ms() + 1000UL
         && !Q65Mod1.Q65TransmitBusy())
      {
      if(t->message == RANDOM_MESSAGE)
         randomMessage(txMessage);
      else
         {
         strncpy(txMessage, t->message, 37);
         txMessage[37] = 0;
         }
      if(t->message == RANDOM_MESSAGE && (t->maxAP > 0 || t->listDecode))
         setDecoderCalls(txMessage);
      if(Q65Mod1.sendData(txMessage))
         {
         lastTxPeriod = periodNum;
         strcpy(sentMsg[periodNum & 3], txMessage);
         sentPeriod[periodNum & 3] = periodNum;
         txDone++;
         r->nSent++;
         char tm[12], utc[8], name[12];
         uint32_t pStart_s = (uint32_t)periodNum*t->period_s;
         hms(pStart_s, tm);
         utcString(pStart_s, utc);
         Q65Mod1.getModeName(name);
         Serial.printf("TX\t%d\t%d/%d\t%s\t+%s\t%s\t%s\n", entryNum+1, txDone, t->nTx,
                       utc, tm, name, txMessage);
         }
      }

   // Decode when the spectra are ready
   int st = Q65Dec.service();
   if(st == Q65_ERROR)
      {
      Serial.println("# Q65 decoder error:");
      Q65Dec.printInfo();
      stopRun("# RUN STOPPED");
      return;
      }
   if(rxPeriodNum >= 0 && st == Q65_READY)
      {
      int32_t pn = rxPeriodNum;
      bool sent = (sentPeriod[pn & 3] == pn);
      bool gotIt = false;
      float fExpect = t->f0_Hz + t->offset_Hz;
      int n = Q65Dec.decode(results, 10);
      r->nDecodes++;
      r->sumMs += Q65Dec.getLastDecodeTime_ms();
      for(int i=0; i<n; i++)
         {
         bool good = sent && !gotIt && sameMsg(results[i].msg, sentMsg[pn & 3]);
         Serial.printf("RX\t%d\t%ld\t%d\t%.1f\t%d\t%s\tq%d\t%d\t%.1f\t%s\n",
            entryNum+1, (long)pn, (int)lrintf(results[i].snr2500), results[i].dt,
            (int)lrintf(results[i].freq), results[i].msg, results[i].apType,
            results[i].nAvg, results[i].dopplerSpread, good ? "OK" : "FALSE");
         if(good)
            {
            gotIt = true;
            r->nGood++;
            r->sumSnr += results[i].snr2500;
            r->sumDt  += results[i].dt;
            r->sumDf  += results[i].freq - fExpect;
            }
         else
            r->nFalse++;
         }
      if(sent && !gotIt)
         {
         r->nMiss++;
         Serial.printf("MISS\t%d\t%ld\t%s\n", entryNum+1, (long)pn, sentMsg[pn & 3]);
         }
      rxPeriodNum = -1;
      }

   // Entry done when all are sent and the last one is decoded
   if(txDone >= t->nTx && rxPeriodNum < 0 && !Q65Mod1.Q65TransmitBusy())
      {
      r->done = true;
      printResultHeader();
      printResult(entryNum);
      entryNum++;
      entryApplied = false;
      if(entryNum >= nEntries)
         {
         char tm[12];
         hms((millis() - runStart_ms)/1000, tm);
         runActive = false;
         Serial.printf("# RUN COMPLETE  +%s\n", tm);
         printSummary();
         }
      }
   }
