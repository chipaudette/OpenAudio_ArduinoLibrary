/*
 * CWReceiveAdvanced.ino
 *
 * Reads Morse code (CW) from receiver audio with radioCWDemodulator_F32,
 * using presets for different kinds of signals.  This is a framework to
 * build on; for the simplest use of the class see CWReceive.ino.
 * Input is the left channel of the Teensy Audio Adaptor line input
 * (SGTL5000); the same audio goes to the headphone and line outputs.
 * Teensy 4.x or 3.6.  This INO is in the public domain.
 *
 *   audioInI2S1 --+--> CWDemod1        Decoder, looks +/-100 Hz or less
 *                 +--> fft1            For tuning over a wider range
 *                 +--> audioOutI2S1    Left and right
 *                 +--> peakL           Input level.  Also peakR, from the
 *                                      right input, which has no other use
 *
 * Presets:
 *   1 General        400 to 1000 Hz, 10 to 30 WPM, fast adaptation.  For
 *                    stronger signals, including poorly sent Morse.
 *   2 Good operator  500 to 700 Hz, 13 to 35 WPM, medium adaptation.
 *   3 Very weak      550 to 650 Hz, 10 to 17 WPM, slow adaptation.  Expects
 *                    well sent Morse, so noise confuses it less.  It takes
 *                    8 s or more to start, and the text lags by 2 s.
 *
 * TUNING  The decoder looks at most 100 Hz either side of its pitch.  When
 * a preset covers more than that, autoTune() finds the strongest tone with
 * the FFT and moves the decoder to it.  It never moves while the decoder is
 * copying a station.  Moving restarts the decoder, so the first second or
 * so of a new station at a new pitch can be missed.
 *
 * DICTIONARY  Decoded text can be corrected with the word lists in
 * cwWords.h, by cwDictionary.h.  It joins words that were broken up, "Q TH",
 * and corrects words with wrong characters.  Words that it changed are
 * printed in lower case.  It looks ahead, so its text comes about 4 words
 * later than the raw text.  The choices for printing, command d, are
 *   dictionary   Corrected text
 *   short        Corrected text, with what was received after each word that
 *                was changed, in curly brackets:  QTH {Q TH}
 *   raw          As received
 *   both         Each line of raw text followed by the same words corrected
 *
 * LINE STATUS  Each line of text starts with a short status, command S:
 *   [f750 n-7.7 w22 j8]
 * f is the pitch, Hz, n the SNR, dB in 2500 Hz as for WSJT-X, w the speed,
 * WPM, and j the jitter, the spread in the length of the dots and dashes, %.
 * Small j is a keyer, large is a rough fist or a noisy signal.  These are
 * from when the line was started.
 *
 * INPUT LEVELS  Command p prints the peak levels of the left and right inputs
 * every second, for setting up.  They are in dB below full scale, where the
 * input clips.  The decoder uses only the left input, so if the signal shows
 * up on R, move the wire.  The level is not critical.  Peaks of about -30 to
 * -10 dB on the strongest signals are good; keep them below -3 dB.
 *
 * Serial commands (type, then Enter):
 *   ?        Help and the preset in use
 *   1 2 3    Select a preset (restarts the decoder)
 *   d        Text printed: dictionary, short, raw, or both
 *   s        Status: pitch, SNR, speed, the sender's timing, input levels
 *   S        Short status at the start of each line, on/off
 *   v        Status every 10 s, on/off
 *   p        Peak input levels, L and R, every second, on/off
 *   r        Reset the decoder
 */

#include "Arduino.h"
#include "OpenAudio_ArduinoLibrary.h"
#include "AudioStream_F32.h"
#include <Audio.h>
#include "cwDictionary.h"
#include "cwWords.h"

const float sample_rate_Hz = 48000.0f;
const int   audio_block_samples = 128;
AudioSettings_F32 audio_settings(sample_rate_Hz, audio_block_samples);

AudioInputI2S_F32         audioInI2S1(audio_settings);
radioCWDemodulator_F32    CWDemod1(audio_settings);
AudioAnalyzeFFT1024_F32   fft1;
AudioAnalyzePeak_F32      peakL(audio_settings);
AudioAnalyzePeak_F32      peakR(audio_settings);
AudioOutputI2S_F32        audioOutI2S1(audio_settings);
AudioConnection_F32       patchCord1(audioInI2S1, 0, CWDemod1, 0);
AudioConnection_F32       patchCord2(audioInI2S1, 0, fft1, 0);
AudioConnection_F32       patchCord3(audioInI2S1, 0, audioOutI2S1, 0);
AudioConnection_F32       patchCord4(audioInI2S1, 0, audioOutI2S1, 1);
AudioConnection_F32       patchCord5(audioInI2S1, 0, peakL, 0);
AudioConnection_F32       patchCord6(audioInI2S1, 1, peakR, 0);
AudioControlSGTL5000      sgtl5000_1;

// ---------------- Presets ----------------
// To add one, add a line to presets[].  The number typed selects it.
struct cwPreset {
   const char* name;
   float    loHz, hiHz;         // Tuning range
   float    minWpm, maxWpm;     // Speed range
   float    adaptation;         // 1 is medium, more is faster
   float    minCharSpace;       // Least character space, dots.  0 allows any fist
   uint16_t acqMarks;           // Marks, and least and most seconds, that are
   float    acqMinSec, acqMaxSec;   // collected before copy starts
   float    latency;            // Look-ahead, s
   };

const cwPreset presets[] = {
//  name              lo     hi     WPM       adapt  space  marks  min  max   latency
   {"General",        400,  1000,   10, 30,   1.5f,  0.0f,  24,    5,   12,   1.0f},
   {"Good operator",  500,   700,   13, 35,   1.0f,  2.0f,  16,    4,   10,   1.0f},
   {"Weak signals",   550,   650,   10, 17,   0.4f,  2.3f,  30,    8,   14,   2.0f},
   };
const int nPresets = sizeof(presets)/sizeof(presets[0]);
int currentPreset = 0;          // Index, one less than the number typed

float pitch = 600.0f;           // Where the decoder is set now, Hz
float searchHz = 100.0f;        // How far it looks either side, Hz

bool     verbose = false;
uint32_t tStatus = 0;
int      column = 0;

// ---------------- Decoded text ----------------
enum { TEXT_DICTIONARY, TEXT_SHORT, TEXT_RAW, TEXT_BOTH, N_TEXT };
const char* const textNames[N_TEXT] = {"dictionary", "short", "raw", "both"};
int textMode = TEXT_DICTIONARY;

const bool SHOW_CHANGES = true;      // Words changed by the dictionary in lower case
const uint32_t FLUSH_MS = 4000;      // Print the words held when text stops this long
const int LINE_LENGTH = 110;         // Characters in a line, with the line status
const int STATUS_WIDTH = 24;         // Line status is filled out to this, to line up the text

CWDictionary dictionary;
uint32_t tLastChar = 0;
char rawLine[160], dictLine[160];    // For TEXT_BOTH

bool     lineStatus = true;          // Short status at the start of each line
cwStatus textStatus;                 // Status when text was last received
bool     haveStatus = false;

// Print the short status, or only its width in spaces
void printLineStatus(bool blank) {
   if(!lineStatus)  return;
   char s[48] = "", num[16];
   if(haveStatus && !blank)
      {
      dtostrf(textStatus.snr_dB, 1, 1, num);
      snprintf(s, sizeof(s), "[f%d n%s w%d j%d]", (int)(textStatus.pitch_Hz + 0.5f), num,
               (int)(textStatus.wpm + 0.5f), (int)(textStatus.markSpread + 0.5f));
      }
   Serial.print(s);
   for(int k=strlen(s); k<STATUS_WIDTH; k++)  Serial.print(' ');
   }

void endLine(void) {
   if(column > 0)  Serial.println();
   column = 0;
   }

// Get ready to print k characters that should stay together
void startText(int k) {
   if(column + k > LINE_LENGTH)  endLine();
   if(column == 0)
      {
      printLineStatus(false);
      if(lineStatus)  column = STATUS_WIDTH;
      }
   }

void printBoth(void) {
   if(rawLine[0] == 0)  return;
   printLineStatus(false);  Serial.print("Raw:  ");  Serial.println(rawLine);
   printLineStatus(true);   Serial.print("Dict: ");  Serial.println(dictLine);
   Serial.println();
   rawLine[0] = dictLine[0] = 0;
   }

// The dictionary calls this with each finished word
void gotWord(const char* word, const char* raw, bool changed) {
   char w[2*CWW_MAX_LEN + 1];
   bool lower = changed && SHOW_CHANGES && textMode != TEXT_SHORT;   // Short has { } instead
   int k = 0;
   for(; word[k]; k++)
      w[k] = (lower && word[k] >= 'A' && word[k] <= 'Z') ? word[k] + 32 : word[k];
   w[k] = 0;
   if(textMode == TEXT_BOTH)
      {
      if(strlen(rawLine) + strlen(raw) > 64 || strlen(dictLine) + k > 64)  printBoth();
      strcat(rawLine, raw);  strcat(rawLine, " ");
      strcat(dictLine, w);   strcat(dictLine, " ");
      return;
      }
   bool showRaw = changed && textMode == TEXT_SHORT;
   if(showRaw)  k += strlen(raw) + 3;                // For " {" and "}"
   startText(k);
   Serial.print(w);
   if(showRaw)  { Serial.print(" {");  Serial.print(raw);  Serial.print("}"); }
   Serial.print(" ");
   column += k + 1;
   }

// Print everything that is being held
void flushText(void) {
   dictionary.flush();
   printBoth();
   }

// Every decoded character comes through here
void gotChar(char c) {
   tLastChar = millis();
   if(textMode != TEXT_RAW)  { dictionary.put(c);  return; }
   if(c == ' ' && (column == 0 || column > LINE_LENGTH - 10))  { endLine();  return; }
   if(column == 0)  startText(1);
   Serial.print(c);
   column++;
   }

void readText(void) {
   // available() also runs the decoder, so call it often
   if(!CWDemod1.available())  return;
   // Keep the status that goes with this text.  Between stations it is of noise.
   cwStatus st;
   CWDemod1.getStatus(&st);
   if(st.state == CWD_STATE_TRACK || !haveStatus)  { textStatus = st;  haveStatus = true; }
   while(CWDemod1.available())
      gotChar((char)CWDemod1.read());
   }

// ---------------- Tuning ----------------
const int   FFT_AVERAGE = 24;        // FFT's averaged, 10.7 ms each, 0.26 s
const float TUNE_MIN_DB = 10.0f;     // Tone needed over the noise, dB
const float TUNE_BETTER_DB = 3.0f;   // And over anything the decoder can see now
const int   TUNE_COUNT = 3;          // Times in a row, to ignore clicks
const int   TUNE_MAX_BINS = 32;
int tuneCount = 0;
int tuneBin = 0;

void setDecoderPitch(float f) {
   readText();                       // reset() discards waiting text
   flushText();
   endLine();                        // So the line status is of the new pitch
   haveStatus = false;
   pitch = f;
   CWDemod1.setPitch(pitch, searchHz);
   CWDemod1.reset();
   tuneCount = 0;
   }

// Move the decoder to the strongest tone in the preset's range, if that is
// outside of what the decoder covers now.
void autoTune(void) {
   if(!fft1.available())  return;
   const cwPreset& p = presets[currentPreset];
   if(p.hiHz - p.loHz <= 2.0f*searchHz)  return;     // Decoder covers it all

   cwStatus st;
   CWDemod1.getStatus(&st);
   if(st.state == CWD_STATE_TRACK)  { tuneCount = 0;  return; }

   const float binHz = sample_rate_Hz/1024.0f;       // 46.9 Hz
   int b0 = (int)(p.loHz/binHz + 0.5f);
   int b1 = (int)(p.hiHz/binHz + 0.5f);
   if(b1 - b0 >= TUNE_MAX_BINS)  b1 = b0 + TUNE_MAX_BINS - 1;

   // Strongest bin, strongest that the decoder already covers, and a sorted
   // copy for the noise level
   float sorted[TUNE_MAX_BINS];
   float best = 0.0f, covered = 0.0f;
   int   n = 0, bestBin = b0;
   for(int b=b0; b<=b1; b++)
      {
      float v = fft1.read(b);
      if(v > best)  { best = v;  bestBin = b; }
      if(fabsf(b*binHz - pitch) < searchHz - 0.5f*binHz && v > covered)  covered = v;
      int j = n++;
      while(j > 0 && sorted[j-1] > v)  { sorted[j] = sorted[j-1];  j--; }
      sorted[j] = v;
      }
   float noise = sorted[n/3];                        // Mostly free of the signal

   // Keep the decoder's window inside of the preset's range.  Near an end
   // of the range it may already be as close as it can get.
   float target = constrain(bestBin*binHz, p.loHz + searchHz, p.hiHz - searchHz);
   bool move = fabsf(bestBin*binHz - pitch) >= searchHz - 0.5f*binHz &&
               fabsf(target - pitch) > 1.0f &&
               best > noise*powf(10.0f, 0.1f*TUNE_MIN_DB) &&
               best > covered*powf(10.0f, 0.1f*TUNE_BETTER_DB);
   if(!move)  { tuneCount = 0;  return; }
   if(tuneCount > 0 && abs(bestBin - tuneBin) > 1)  tuneCount = 0;
   tuneBin = bestBin;
   if(++tuneCount >= TUNE_COUNT)  setDecoderPitch(target);
   }

// ---------------- Input levels ----------------
const uint32_t LEVEL_MS = 1000;      // Peaks are over this time
const float LEVEL_HIGH_DB = -3.0f;   // Warn above this
bool     showLevels = false;         // Print every time they are measured
uint32_t tLevel = 0;
float    maxL = 0.0f, maxR = 0.0f;   // Being measured
float    levelL = 0.0f, levelR = 0.0f;   // Latest finished, 1.0 is full scale

void printLevel(const char* name, float v) {
   float dB = (v > 1.0e-6f) ? 20.0f*log10f(v) : -120.0f;
   Serial.print(name);  Serial.print(dB, 1);
   if(dB > LEVEL_HIGH_DB)  Serial.print(" TOO HIGH");
   }

void printLevels(void) {
   Serial.print("Input peak, dB full scale:");
   printLevel("  L ", levelL);
   printLevel("  R ", levelR);
   Serial.println();
   }

// Call often.  The peaks are read as they come and the highest are kept, so
// that the time between dots and dashes doesn't matter.
void readLevels(void) {
   if(peakL.available())  { float v = peakL.read();  if(v > maxL)  maxL = v; }
   if(peakR.available())  { float v = peakR.read();  if(v > maxR)  maxR = v; }
   if(millis() - tLevel < LEVEL_MS)  return;
   tLevel = millis();
   levelL = maxL;  levelR = maxR;
   maxL = maxR = 0.0f;
   if(showLevels)  { endLine();  printLevels(); }
   }

// ---------------- Commands ----------------
void printTextMode(void) {
   Serial.print("Text: ");  Serial.println(textNames[textMode]);
   }

void printPreset(void) {
   const cwPreset& p = presets[currentPreset];
   Serial.print("Preset ");   Serial.print(currentPreset + 1);
   Serial.print(" ");         Serial.print(p.name);
   Serial.print(":  ");       Serial.print(p.loHz, 0);
   Serial.print(" to ");      Serial.print(p.hiHz, 0);
   Serial.print(" Hz  ");     Serial.print(p.minWpm, 0);
   Serial.print(" to ");      Serial.print(p.maxWpm, 0);
   Serial.println(" WPM");
   }

void setPreset(int k) {
   currentPreset = k;
   const cwPreset& p = presets[k];
   searchHz = 0.5f*(p.hiHz - p.loHz);
   if(searchHz > 100.0f)  searchHz = 100.0f;         // The most the decoder can do
   CWDemod1.setSpeedLimits(p.minWpm, p.maxWpm);
   CWDemod1.setAdaptation(p.adaptation);
   CWDemod1.setMinCharSpace(p.minCharSpace);
   CWDemod1.setAcquire(p.acqMarks, p.acqMinSec, p.acqMaxSec);
   CWDemod1.setLatency(p.latency);
   setDecoderPitch(0.5f*(p.loHz + p.hiHz));          // Also restarts the decoder
   }

void printHelp(void) {
   Serial.println("? help  d dictionary/short/raw/both  s status  S status on each line");
   Serial.println("v status every 10 s  p peak input levels every 1 s  r reset  Presets:");
   for(int k=0; k<nPresets; k++)
      {
      Serial.print("  ");  Serial.print(k + 1);
      Serial.print(" ");   Serial.println(presets[k].name);
      }
   printPreset();
   printTextMode();
   }

void printStatus(void) {
   Serial.println();
   Serial.print("Preset ");             Serial.print(currentPreset + 1);
   Serial.print("  decoder set to ");   Serial.print(pitch, 0);
   Serial.print(" +/- ");               Serial.print(searchHz, 0);
   Serial.println(" Hz");
   CWDemod1.printStatus();
   printLevels();
   column = 0;
   }

void doCommand(char c) {
   Serial.println();
   column = 0;
   if(c >= '1' && c < '1' + nPresets)  { setPreset(c - '1');  printPreset(); }
   else if(c == '?')  printHelp();
   else if(c == 'd')  { flushText();  endLine();  textMode = (textMode + 1) % N_TEXT;  printTextMode(); }
   else if(c == 's')  printStatus();
   else if(c == 'S')  { lineStatus = !lineStatus;  Serial.println(lineStatus ? "Line status on" : "Line status off"); }
   else if(c == 'v')  { verbose = !verbose;  Serial.println(verbose ? "Status every 10 s" : "Status off"); }
   else if(c == 'p')  { showLevels = !showLevels;  Serial.println(showLevels ? "Input levels every 1 s" : "Input levels off"); }
   else if(c == 'r')  { readText();  flushText();  endLine();  haveStatus = false;  CWDemod1.reset();  Serial.println("Reset"); }
   column = 0;
   }

void readCommands(void) {
   while(Serial.available())
      {
      char c = Serial.read();
      if(c > ' ')  doCommand(c);                     // All are one character
      }
   }

// ---------------- Setup and loop ----------------
void setup(void) {
   Serial.begin(9600);  delay(1000);
   Serial.println("CWReceiveAdvanced.ino  radioCWDemodulator_F32");
   AudioMemory_F32(40, audio_settings);
   sgtl5000_1.enable();
   sgtl5000_1.inputSelect(AUDIO_INPUT_LINEIN);
   sgtl5000_1.volume(0.5f);
   fft1.setOutputType(FFT_POWER);
   fft1.setNAverage(FFT_AVERAGE);
   dictionary.begin(gotWord);
   dictionary.addWords(wordsCW, false);              // false: all alike
   dictionary.addWords(wordsCWMore, false);
   dictionary.addWords(wordsEnglishMore, true);      // true: most common first
   dictionary.addWords(wordsEnglish, true);
   dictionary.addWords(wordsNames, true);
   setPreset(0);
   printHelp();
   }

void loop(void) {
   readCommands();
   readText();
   readLevels();
   if((dictionary.waiting() || rawLine[0]) && millis() - tLastChar > FLUSH_MS)  flushText();
   autoTune();
   if(verbose && millis() - tStatus > 10000)
      {
      tStatus = millis();
      printStatus();
      }
   }
