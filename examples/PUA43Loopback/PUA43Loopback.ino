/*
 * PUA43Loopback.ino     TEST ONLY, NOT FOR OVER-THE-AIR USE
 *
 * PUA43 transmit and receive in one Teensy, with no radio and no cable.
 * RadioPUA43Modulator_F32 makes the message, radioCWModulator_F32 the
 * 375 Hz tuning tone, and Gaussian white noise from AudioSynthGaussian_F32
 * is added at a set SNR.  The sum goes to RadioPUA43Demodulator_F32, which
 * receives every minute, and to the I2S outputs to listen to (or to feed
 * a DSP-10).  Each minute prints the estimate and how many characters are
 * right, so the time to copy at a given SNR can be seen.
 * Teensy 4.x.  This INO is in the public domain.
 *
 * Audio graph:
 *
 *   GaussianWhiteNoise1 --> mixer4_1 ch 0 --+--> PUA43Demod1
 *   PUA43Mod1 ------------> mixer4_1 ch 1   +--> audioOutI2S1 L and R
 *   CW1 (375 Hz) ---------> mixer4_1 ch 2
 *
 * SNR is as WSJT-X defines it: signal power over the noise power in
 * 2500 Hz.  As in Q65TransmitNoise.ino, the noise standard deviation stays
 * at noiseSD and the signal amplitude is
 *       A = noiseSD * sqrt(10000 * SNR / fs)    (SNR as a power ratio)
 * The tuning tone is sent at the same level.
 *
 * Timing.  No real clock is needed here.  The minutes are counted from
 * the = command, by millis(), and the minute of the day (for the stir)
 * starts at startMinuteOfDay and counts up.  Every minute is both sent and
 * received.
 *
 * Serial commands (Serial Monitor; type the command, then Enter):
 *   ?          Help and settings
 *   =          Start (or restart) the run, clearing the estimate
 *   x          Stop
 *   s n        SNR, dB in 2500 Hz, -45 to 0, e.g.  s -30
 *   A B C      Spacing
 *   1 2        Length 14 or 28
 *   m text     Message
 *   n          Noise on/off
 *   r          Clear the estimate (the run continues)
 *   i          Demodulator information
 */

#include "Arduino.h"
#include "OpenAudio_ArduinoLibrary.h"
#include "AudioStream_F32.h"
#include <Audio.h>

const float sample_rate_Hz = 48000.0f;
const int   audio_block_samples = 128;
AudioSettings_F32 audio_settings(sample_rate_Hz, audio_block_samples);

AudioSynthGaussian_F32     GaussianWhiteNoise1(audio_settings);
RadioPUA43Modulator_F32    PUA43Mod1(audio_settings);
radioCWModulator_F32       CW1(audio_settings);
AudioMixer4_F32            mixer4_1(audio_settings);
RadioPUA43Demodulator_F32  PUA43Demod1(audio_settings);
AudioOutputI2S_F32         audioOutI2S1(audio_settings);
AudioConnection_F32        patchCord1(GaussianWhiteNoise1, 0, mixer4_1, 0);
AudioConnection_F32        patchCord2(PUA43Mod1, 0, mixer4_1, 1);
AudioConnection_F32        patchCord3(CW1, 0, mixer4_1, 2);
AudioConnection_F32        patchCord4(mixer4_1, 0, PUA43Demod1, 0);
AudioConnection_F32        patchCord5(mixer4_1, 0, audioOutI2S1, 0);
AudioConnection_F32        patchCord6(mixer4_1, 0, audioOutI2S1, 1);
AudioControlSGTL5000       sgtl5000_1;

const float    noiseSD = 0.1f;         // Keep at 0.15 or less
const uint16_t startMinuteOfDay = 600; // 10:00 UT, any value 0 to 1439
float snr_dB = -30.0f;
bool  noiseOn = true;
char  message[PUA43_MAX_LENGTH + 1] = "W7PUA DE W7SZ";

bool     running = false;
uint32_t runStart_ms = 0;
int32_t  lastMinute = -1;
uint16_t minuteOfDay = 0;
int      firstAllRight = -1;           // Minute when all characters were first right
pua43Result res;

void setSNR(float _snr) {
   snr_dB = constrain(_snr, -45.0f, 0.0f);
   float a = noiseSD*sqrtf(10000.0f*powf(10.0f, 0.1f*snr_dB)/sample_rate_Hz);
   PUA43Mod1.amplitude(a);
   CW1.amplitude(a);
   }

void setNoise(bool _on) {
   noiseOn = _on;
   GaussianWhiteNoise1.amplitude(noiseOn ? noiseSD : 0.0f);
   }

void printSettings(void) {
   char name[12];
   PUA43Mod1.getModeName(name);
   Serial.print("Mode ");      Serial.print(name);
   Serial.print("  SNR ");     Serial.print(snr_dB, 1);
   Serial.print(" dB  Noise ");Serial.print(noiseOn ? "on" : "off");
   Serial.print("  Message |");Serial.print(PUA43Mod1.getMessage());
   Serial.println("|");
   Serial.println(running ? "Running" : "Stopped, = to start");
   }

void printHelp(void) {
   Serial.println("? help  = start  x stop  s n SNR dB  A/B/C spacing  1/2 length 14/28");
   Serial.println("m text message  n noise on/off  r clear estimate  i info");
   printSettings();
   }

// A change of mode or message needs the receiver cleared too
void restart(void) {
   PUA43Demod1.setSpacing(PUA43Mod1.getSpacingChar());
   PUA43Demod1.setLength(PUA43Mod1.getLength());
   PUA43Demod1.clearIntegration();
   PUA43Demod1.clearTuning();
   firstAllRight = -1;
   }

char cmd[48];
int  cmdLen = 0;

void doCommand(void) {
   char c = cmd[0];
   char* arg = cmd + 1;
   while(*arg == ' ')  arg++;
   if(c == '?')                   printHelp();
   else if(c == '=')
      {
      restart();
      running = true;
      runStart_ms = millis();
      lastMinute = -1;
      Serial.println("# RUN START");
      printSettings();
      }
   else if(c == 'x')              { running = false;  PUA43Mod1.cancelTransmit();
                                    PUA43Demod1.stopReceive();  Serial.println("Stopped"); }
   else if(c == 's')              { setSNR(atof(arg));  printSettings(); }
   else if(c >= 'A' && c <= 'C')  { PUA43Mod1.setSpacing(c);  restart();  printSettings(); }
   else if(c == '1')              { PUA43Mod1.setLength(14);  restart();  printSettings(); }
   else if(c == '2')              { PUA43Mod1.setLength(28);  restart();  printSettings(); }
   else if(c == 'm')              { PUA43Mod1.setMessage(arg);  restart();  printSettings(); }
   else if(c == 'n')              { setNoise(!noiseOn);  printSettings(); }
   else if(c == 'r')              { PUA43Demod1.clearIntegration();  firstAllRight = -1;
                                    Serial.println("Estimate cleared"); }
   else if(c == 'i')              PUA43Demod1.printInfo();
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

void setup(void) {
   Serial.begin(9600);  delay(500);
   Serial.println("PUA43Loopback.ino   TEST ONLY");
   AudioMemory_F32(30, audio_settings);
   AudioMemory(10);
   sgtl5000_1.enable();

   mixer4_1.gain(0, 1.0f);
   mixer4_1.gain(1, 1.0f);
   mixer4_1.gain(2, 1.0f);
   PUA43Mod1.setSpacing('A');
   PUA43Mod1.setLength(14);
   PUA43Mod1.setMessage(message);
   CW1.setFrequency(PUA43_TUNE_HZ);
   setSNR(snr_dB);
   setNoise(true);
   restart();
   printHelp();
   }

bool tuneOn = false;

void loop(void) {
   readCommands();
   if(!running)
      return;

   uint32_t t = millis() - runStart_ms;
   int32_t  minuteNum = (int32_t)(t/60000UL);
   uint32_t msInMinute = t % 60000UL;

   if(minuteNum != lastMinute)            // Top of the minute: send and receive
      {
      lastMinute = minuteNum;
      minuteOfDay = (uint16_t)((startMinuteOfDay + minuteNum) % 1440);
      CW1.enableManualCW(true);
      PUA43Mod1.startMinute(minuteOfDay);
      PUA43Demod1.startMinute(minuteOfDay);
      }
   if(msInMinute >= 56000 && msInMinute < 59700 && !tuneOn)
      { tuneOn = true;   CW1.manualCWKey(true); }
   if(msInMinute >= 59700 && tuneOn)
      { tuneOn = false;  CW1.manualCWKey(false); }

   if(PUA43Demod1.available())
      {
      PUA43Demod1.getResults(&res);
      if(res.slot == PUA43_MSG_SLOTS)    // End of the minute
         {
         const char* sent = PUA43Mod1.getMessage();
         int nRight = 0;
         for(int p=0; p<res.length; p++)
            if(res.best[p] == sent[p])  nRight++;
         if(nRight == res.length && firstAllRight < 0)
            firstAllRight = (int)res.nMinutes;
         char s[100];
         sprintf(s, "Minute %3lu  R=%2u  |%s|  right %2d/%d  level |",
                 (unsigned long)res.nMinutes, res.stir, res.best, nRight, res.length);
         Serial.print(s);
         for(int p=0; p<res.length; p++)  Serial.print(res.level[p]);
         sprintf(s, "|  tune %+.2f Hz", res.freqError_Hz);
         Serial.print(s);
         if(firstAllRight > 0)
            { Serial.print("  all right at minute ");  Serial.print(firstAllRight); }
         Serial.println();
         }
      }
   }
