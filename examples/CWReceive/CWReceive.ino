/*
 * CWReceive.ino
 *
 * Reads Morse code (CW) from receiver audio with radioCWDemodulator_F32
 * and prints the text on the Serial Monitor.  Input is the left channel of
 * the Teensy Audio Adaptor line input (SGTL5000); the same audio goes to
 * the headphone and line outputs so you can listen along.
 * Teensy 4.x or 3.6.  This INO is in the public domain.
 *
 * Tune the signal to about 600 Hz (the decoder looks 100 Hz either side;
 * change with p).  A new station takes a few seconds to come up: the
 * decoder collects its first marks, finds its pitch, speed and timing,
 * and then prints those first characters.  After that the text lags the
 * audio by about a second, the look-ahead that lets it decide characters
 * well.  Use s to see what it has measured: speed, weight, dash/dot ratio
 * and spacings of the station being copied.
 *
 * Serial commands (type, then Enter):
 *   ?            Help and settings
 *   s            Status: pitch, SNR, speed, the sender's timing
 *   v            Status every 10 s, on/off
 *   p Hz [search]  Pitch to look for and how far either side, Hz
 *   w min max    Speed limits, WPM (5 60)
 *   l sec        Look-ahead (latency), s (1.0)
 *   g weight     Preference for common characters: 0 off (code groups), 1
 *   q dB         Squelch: tone above the noise to decode, dB (6), 0 = off
 *   m dB         Least SNR in the detection bandwidth to decode, dB (8.5)
 *   c            Prosigns as <AR> or as + = ( % etc., toggle
 *   r            Reset: clear everything, including remembered stations
 */

#include "Arduino.h"
#include "OpenAudio_ArduinoLibrary.h"
#include "AudioStream_F32.h"
#include <Audio.h>

const float sample_rate_Hz = 48000.0f;
const int   audio_block_samples = 128;
AudioSettings_F32 audio_settings(sample_rate_Hz, audio_block_samples);

AudioInputI2S_F32         audioInI2S1(audio_settings);
radioCWDemodulator_F32    CWDemod1(audio_settings);
AudioOutputI2S_F32        audioOutI2S1(audio_settings);
AudioConnection_F32       patchCord1(audioInI2S1, 0, CWDemod1, 0);
AudioConnection_F32       patchCord2(audioInI2S1, 0, audioOutI2S1, 0);
AudioConnection_F32       patchCord3(audioInI2S1, 0, audioOutI2S1, 1);
AudioControlSGTL5000      sgtl5000_1;

float pitch = 600.0f, searchHz = 100.0f;
float minWpm = 5.0f, maxWpm = 60.0f;
bool  prosignChars = false;
bool  verbose = false;
int   column = 0;

char cmd[48];
int  cmdLen = 0;

void printHelp(void) {
   Serial.println();
   Serial.println("? help  s status  v status every 10 s  p Hz [search]  w min max WPM");
   Serial.println("l latency s  g language weight  q squelch dB  m min SNR dB  c prosigns  r reset");
   Serial.print("Pitch ");     Serial.print(pitch, 0);
   Serial.print(" +/- ");      Serial.print(searchHz, 0);
   Serial.print(" Hz   Speed "); Serial.print(minWpm, 0);
   Serial.print(" to ");       Serial.print(maxWpm, 0);
   Serial.println(" WPM");
   column = 0;
   }

void doCommand(void) {
   char c = cmd[0];
   char* arg = cmd + 1;
   while(*arg == ' ')  arg++;
   Serial.println();
   if(c == '?')       printHelp();
   else if(c == 's')  CWDemod1.printStatus();
   else if(c == 'v')  { verbose = !verbose;  Serial.println(verbose ? "Status every 10 s" : "Status off"); }
   else if(c == 'p')
      {
      float a = pitch, b = searchHz;
      sscanf(arg, "%f %f", &a, &b);
      pitch = a;  searchHz = b;
      CWDemod1.setPitch(pitch, searchHz);
      printHelp();
      }
   else if(c == 'w')
      {
      float a = minWpm, b = maxWpm;
      sscanf(arg, "%f %f", &a, &b);
      minWpm = a;  maxWpm = b;
      CWDemod1.setSpeedLimits(minWpm, maxWpm);
      printHelp();
      }
   else if(c == 'l')  { CWDemod1.setLatency(atof(arg));        Serial.println("Latency set"); }
   else if(c == 'g')  { CWDemod1.setLanguageWeight(atof(arg)); Serial.println("Language weight set"); }
   else if(c == 'q')  { CWDemod1.setSquelch(atof(arg));        Serial.println("Squelch set"); }
   else if(c == 'm')  { CWDemod1.setMinSNR(atof(arg));         Serial.println("Least SNR set"); }
   else if(c == 'c')
      {
      prosignChars = !prosignChars;
      CWDemod1.setProsignChars(prosignChars);
      Serial.println(prosignChars ? "Prosigns as + = ( % & #" : "Prosigns as <AR> <BT> ...");
      }
   else if(c == 'r')  { CWDemod1.reset();  Serial.println("Reset"); }
   column = 0;
   }

void readCommands(void) {
   while(Serial.available())
      {
      char c = Serial.read();
      if(c == '\r' || c == '\n')
         {
         if(cmdLen > 0)  { cmd[cmdLen] = 0;  doCommand();  cmdLen = 0; }
         }
      else if(cmdLen < (int)sizeof(cmd) - 1)
         cmd[cmdLen++] = c;
      }
   }

void setup(void) {
   Serial.begin(9600);  delay(1000);
   Serial.println("CWReceive.ino  radioCWDemodulator_F32");
   AudioMemory_F32(20, audio_settings);
   sgtl5000_1.enable();
   sgtl5000_1.inputSelect(AUDIO_INPUT_LINEIN);
   sgtl5000_1.volume(0.5f);
   CWDemod1.setPitch(pitch, searchHz);
   CWDemod1.setSpeedLimits(minWpm, maxWpm);
   printHelp();
   }

uint32_t tStatus = 0;

void loop(void) {
   readCommands();
   // available() also runs the decoder, so call it often
   while(CWDemod1.available())
      {
      char c = (char)CWDemod1.read();
      if(c == ' ' && column > 64)  { Serial.println();  column = 0;  continue; }
      Serial.print(c);
      column++;
      }
   if(verbose && millis() - tStatus > 10000)
      {
      tStatus = millis();
      Serial.println();
      CWDemod1.printStatus();
      column = 0;
      }
   }
