/*
 * Q65Receive.ino
 *
 * Receives WSJT-X Q65 messages using RadioQ65Demodulator_F32 (audio class)
 * and RadioQ65Decoder (called from loop()).  Input is the left channel of
 * the Teensy Audio Adaptor line input (SGTL5000).  Teensy 4.x.
 * This INO is in the public domain.
 *
 * Timing: like Q65Transmit.ino, this INO keeps its own clock, zeroed by
 * '=' at the top of a UTC minute.  A new receive period starts every
 * T/R period from that zero.  For real use, replace this with GPS or
 * RTC timing.
 *
 * Input level: use 'p' to show the peak level of the 6 kHz signal.  With
 * the receiver connected and no signals, aim for about 0.05 to 0.3.
 *
 * Serial commands (Serial Monitor, no line ending needed):
 *   ?          Help and current settings
 *   =          Zero the clock (press at the top of a UTC minute)
 *   A to E     Submode
 *   q w e r y  T/R period 15, 30, 60, 120, 300 s
 *   + -        Rx frequency up/down 50 Hz
 *   ] [        Rx tolerance up/down
 *   s          Toggle "Rx window only" (single decode)
 *   a          Toggle averaging
 *   c          Clear the averages
 *   p          Print the input peak level
 *   i          Print decoder information
 */

#include "Arduino.h"
#include "OpenAudio_ArduinoLibrary.h"
#include "AudioStream_F32.h"
#include <Audio.h>

const float sample_rate_Hz = 48000.0f;
const int   audio_block_samples = 128;
AudioSettings_F32 audio_settings(sample_rate_Hz, audio_block_samples);

AudioInputI2S_F32         audioInI2S1(audio_settings);
RadioQ65Demodulator_F32   Q65Demod1(audio_settings);
AudioConnection_F32       patchCord1(audioInI2S1, 0, Q65Demod1, 0);
AudioControlSGTL5000      sgtl5000_1;

// The decoder is not an audio class.  It reads the demodulator's ring buffer.
RadioQ65Decoder           Q65Dec(Q65Demod1.getRing());

// Station information, for AP and list decoding.  Change these.
const char* myCall = "W7PUA";
const char* dxCall = "K1JT";
const char* dxGrid = "FN20";

uint16_t  period = 30;
char      submode = 'A';
float32_t fRx = 1000.0f;
float32_t fTol = 100.0f;
bool      rxOnly = false;
bool      averaging = false;

q65Result results[10];
uint32_t  clockBase_ms = 0;        // millis() at clock zero
int32_t   lastPeriod = -1;
uint32_t  rxPeriodStart_s = 0;     // Start of the period being received

void setMode(void) {
   // 120 and 300 s symbols are long, so allow a larger ring buffer
   Q65Demod1.begin(period >= 120 ? 65536 : 32768);
   Q65Dec.setMode(period, submode);
   Q65Dec.cancelPeriod();
   lastPeriod = -1;                // Start fresh at the next period
   }

void printSettings(void) {
   char name[12];
   Q65Dec.getModeName(name);
   Serial.print("Mode: ");          Serial.print(name);
   Serial.print("  Rx: ");          Serial.print(fRx, 0);
   Serial.print(" +/- ");           Serial.print(fTol, 0);
   Serial.print(" Hz  Rx only: ");  Serial.print(rxOnly ? "yes" : "no");
   Serial.print("  Averaging: ");   Serial.println(averaging ? "on" : "off");
   }

void printHelp(void) {
   Serial.println("? help  = zero clock  A-E submode  q/w/e/r/y period 15/30/60/120/300");
   Serial.println("+/- Rx freq  ]/[ tolerance  s Rx only  a averaging  c clear avg");
   Serial.println("p input peak  i decoder info");
   printSettings();
   }

void setup(void) {
   Serial.begin(9600);  delay(500);
   Serial.println("Q65Receive.ino");
   AudioMemory_F32(20, audio_settings);
   AudioMemory(10);
   sgtl5000_1.enable();
   sgtl5000_1.inputSelect(AUDIO_INPUT_LINEIN);

   Q65Dec.setMyCall(myCall);
   Q65Dec.setDxCall(dxCall);
   Q65Dec.setDxGrid(dxGrid);
   Q65Dec.setMaxAP(3);
   Q65Dec.enableListDecoding(true);
   Q65Dec.setRxFrequency(fRx, fTol);
   Q65Dec.setDtRange(-1.0f, 1.0f);     // EME: about -0.5, 3.0
   Q65Dec.enableAveraging(averaging);
   setMode();
   clockBase_ms = millis();
   if(Q65Dec.psramPresent())
      Serial.println("PSRAM present");
   printHelp();
   }

void loop(void) {
   if(Serial.available())
      {
      char c = Serial.read();
      if(c == '?')        printHelp();
      else if(c == '=')   { clockBase_ms = millis();  lastPeriod = -1;
                            Q65Dec.cancelPeriod();  Serial.println("Clock zeroed"); }
      else if(c >= 'A' && c <= 'E')  { submode = c;  setMode();  printSettings(); }
      else if(c == 'q')   { period = 15;   setMode();  printSettings(); }
      else if(c == 'w')   { period = 30;   setMode();  printSettings(); }
      else if(c == 'e')   { period = 60;   setMode();  printSettings(); }
      else if(c == 'r')   { period = 120;  setMode();  printSettings(); }
      else if(c == 'y')   { period = 300;  setMode();  printSettings(); }
      else if(c == '+')   { fRx += 50.0f;  Q65Dec.setRxFrequency(fRx, fTol);  printSettings(); }
      else if(c == '-')   { fRx -= 50.0f;  Q65Dec.setRxFrequency(fRx, fTol);  printSettings(); }
      else if(c == ']')   { fTol *= 2.0f;  if(fTol > 400.0f) fTol = 400.0f;
                            Q65Dec.setRxFrequency(fRx, fTol);  printSettings(); }
      else if(c == '[')   { fTol *= 0.5f;  if(fTol < 10.0f) fTol = 10.0f;
                            Q65Dec.setRxFrequency(fRx, fTol);  printSettings(); }
      else if(c == 's')   { rxOnly = !rxOnly;  Q65Dec.setRxWindowOnly(rxOnly);  printSettings(); }
      else if(c == 'a')   { averaging = !averaging;  Q65Dec.enableAveraging(averaging);  printSettings(); }
      else if(c == 'c')   { Q65Dec.clearAverage();  Serial.println("Averages cleared"); }
      else if(c == 'p')   { Serial.print("Peak: ");  Serial.println(Q65Demod1.getPeak(), 4); }
      else if(c == 'i')   Q65Dec.printInfo();
      }

   // Start a receive period at each T/R boundary
   uint32_t t_ms = millis() - clockBase_ms;
   uint32_t period_ms = 1000UL*period;
   int32_t  periodNum = t_ms/period_ms;
   if(periodNum != lastPeriod)
      {
      if(lastPeriod >= 0 || (t_ms % period_ms) < 200)   // Only start on time
         {
         if(!Q65Dec.startPeriod(periodNum & 1) && Q65Dec.service() == Q65_ERROR)
            {
            Serial.println("Q65 decoder error, see:");
            Q65Dec.printInfo();
            }
         rxPeriodStart_s = (periodNum*period) % 3600UL;
         }
      lastPeriod = periodNum;
      }

   // Compute spectra as samples arrive, and decode when ready.  For
   // most settings this is a few seconds before the period ends.
   if(Q65Dec.service() == Q65_READY)
      {
      int n = Q65Dec.decode(results, 10);
      for(int i=0; i<n; i++)
         {
         // WSJT-X style:  mmss  SNR  DT  Freq  Message  q<AP type>
         char line[90];
         sprintf(line, "%02u%02u %4d %5.1f %5d  %-24s q%d",
                 (unsigned)(rxPeriodStart_s/60), (unsigned)(rxPeriodStart_s%60),
                 (int)lrintf(results[i].snr2500), results[i].dt,
                 (int)lrintf(results[i].freq), results[i].msg, results[i].apType);
         Serial.print(line);
         if(results[i].nAvg > 1)
            { Serial.print("  avg ");  Serial.print(results[i].nAvg); }
         if(results[i].dopplerSpread > 0.0f)
            { Serial.print("  spread ");  Serial.print(results[i].dopplerSpread, 1); }
         Serial.println();
         }
      Serial.print("Decode time, ms: ");
      Serial.println(Q65Dec.getLastDecodeTime_ms());
      }
   }
