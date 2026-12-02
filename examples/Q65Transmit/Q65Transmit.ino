/*
 * Q65Transmit.ino
 *
 * Transmits WSJT-X Q65 messages using RadioQ65Modulator_F32.
 * Output is on both I2S channels (Teensy Audio Adaptor, SGTL5000).
 * This INO is in the public domain.
 *
 * Timing: this INO keeps its own clock, zeroed by '=' at the top of a
 * UTC minute.  When enabled, it transmits in the first (even) T/R period
 * of each pair, starting getTxDelay_ms() into the period, as WSJT-X does.
 *
 * Serial commands (Serial Monitor, no line ending needed):
 *   ?         Help and current settings
 *   =         Zero the clock (press at the top of a UTC minute)
 *   t         Toggle transmit on/off
 *   0 to 3    Select message
 *   A to E    Submode
 *   q w e r y T/R period 15, 30, 60, 120, 300 s
 *   + -       Sync tone frequency up/down 50 Hz
 *   x         Cancel the current transmission
 *   i         Print modulator information
 */

#include "Arduino.h"
#include "OpenAudio_ArduinoLibrary.h"
#include "AudioStream_F32.h"
#include <Audio.h>

const float sample_rate_Hz = 48000.0f;
const int   audio_block_samples = 128;
AudioSettings_F32 audio_settings(sample_rate_Hz, audio_block_samples);

RadioQ65Modulator_F32   Q65Mod1(audio_settings);
AudioOutputI2S_F32      audioOutI2S1(audio_settings);
AudioConnection_F32     patchCord1(Q65Mod1, 0, audioOutI2S1, 0);
AudioConnection_F32     patchCord2(Q65Mod1, 0, audioOutI2S1, 1);
AudioControlSGTL5000    sgtl5000_1;

char messages[4][38] = {
   "CQ K1ABC FN42",
   "K1ABC W9XYZ EN37",
   "W9XYZ K1ABC -15",
   "K1ABC W9XYZ RR73" };
int  msgNum = 0;
bool txEnable = false;

uint32_t clockBase_ms = 0;        // millis() at clock zero
int32_t  lastPeriodSent = -1;

void printSettings(void) {
   char name[12];
   Q65Mod1.getModeName(name);
   Serial.print("Mode: ");        Serial.print(name);
   Serial.print("  Sync f0: ");   Serial.print(Q65Mod1.getSyncFrequency(), 1);
   Serial.print(" Hz  Spacing: ");Serial.print(Q65Mod1.getToneSpacing_Hz(), 3);
   Serial.print(" Hz  BW: ");     Serial.print(Q65Mod1.getBandwidth_Hz(), 1);
   Serial.print(" Hz  Tx time: ");Serial.print(Q65Mod1.getTxDuration_s(), 2);
   Serial.println(" s");
   Serial.print("Message ");      Serial.print(msgNum);
   Serial.print(": ");            Serial.println(messages[msgNum]);
   Serial.print("Transmit ");     Serial.println(txEnable ? "ON" : "OFF");
   }

void printHelp(void) {
   Serial.println("? help  = zero clock  t tx on/off  0-3 message  A-E submode");
   Serial.println("q/w/e/r/y period 15/30/60/120/300  +/- freq  x cancel  i info");
   printSettings();
   }

void setup(void) {
   Serial.begin(9600);  delay(500);
   Serial.println("Q65Transmit.ino");
   AudioMemory_F32(20, audio_settings);
   AudioMemory(10);
   sgtl5000_1.enable();

   Q65Mod1.setPeriod(30);
   Q65Mod1.setSubmode('A');
   Q65Mod1.setSyncFrequency(1000.0f);
   Q65Mod1.amplitude(0.5f);
   Q65Mod1.setRampTime_ms(20.0f);
   clockBase_ms = millis();
   printHelp();
   }

void loop(void) {
   if(Serial.available())
      {
      char c = Serial.read();
      bool busy = Q65Mod1.Q65TransmitBusy();
      if(c == '?')                    printHelp();
      else if(c == '=')               { clockBase_ms = millis(); lastPeriodSent = -1;
                                        Serial.println("Clock zeroed"); }
      else if(c == 't')               { txEnable = !txEnable; printSettings(); }
      else if(c >= '0' && c <= '3')   { msgNum = c - '0'; printSettings(); }
      else if(c == 'i')               Q65Mod1.printQ65TransmitInfo();
      else if(c == 'x')               { Q65Mod1.cancelTransmit(); Serial.println("Cancelled"); }
      else if(c == '+')               { Q65Mod1.setSyncFrequency(Q65Mod1.getSyncFrequency() + 50.0f); printSettings(); }
      else if(c == '-')               { Q65Mod1.setSyncFrequency(Q65Mod1.getSyncFrequency() - 50.0f); printSettings(); }
      else if((c >= 'A' && c <= 'E') || c=='q' || c=='w' || c=='e' || c=='r' || c=='y')
         {
         bool ok;
         if(c == 'q')       ok = Q65Mod1.setPeriod(15);
         else if(c == 'w')  ok = Q65Mod1.setPeriod(30);
         else if(c == 'e')  ok = Q65Mod1.setPeriod(60);
         else if(c == 'r')  ok = Q65Mod1.setPeriod(120);
         else if(c == 'y')  ok = Q65Mod1.setPeriod(300);
         else               ok = Q65Mod1.setSubmode(c);
         if(!ok && busy)    Serial.println("Busy, change not made");
         lastPeriodSent = -1;
         printSettings();
         }
      }

   // T/R period timing
   uint32_t t_ms = millis() - clockBase_ms;
   uint32_t period_ms = 1000UL*Q65Mod1.getPeriod();
   int32_t  periodNum = t_ms / period_ms;
   uint32_t intoPeriod_ms = t_ms % period_ms;
   if(txEnable && (periodNum % 2) == 0 && periodNum != lastPeriodSent
         && intoPeriod_ms >= Q65Mod1.getTxDelay_ms()
         && intoPeriod_ms < Q65Mod1.getTxDelay_ms() + 1000
         && !Q65Mod1.Q65TransmitBusy())
      {
      // PTT on would go here
      if(Q65Mod1.sendData(messages[msgNum]))
         {
         lastPeriodSent = periodNum;
         Serial.print("Tx: ");  Serial.println(messages[msgNum]);
         }
      }
   }
