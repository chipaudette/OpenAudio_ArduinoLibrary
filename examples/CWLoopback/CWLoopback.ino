/*
 * CWLoopback.ino     Test Only, Not for over-the-air use.
 *
 * Tests radioCWDemodulator_F32 on the Teensy without a radio:
 * radioCWModulator_F32 sends text, Gaussian white noise is added at a set
 * SNR, and the demodulator reads it.  The sent and decoded text are both
 * printed, and the audio goes to the headphones so you can listen.
 * Teensy 4.x or 3.6 with the Audio Adaptor.  This INO is in the public domain.
 *
 *   CWMod1 ------------> mixer4_1 ch 0 --+--> CWDemod1
 *   GaussianWhiteNoise1 -> mixer4_1 ch 1 --+--> audioOutI2S1 (left and right)
 *
 * SNR is as WSJT-X defines it: the key-down signal power over the noise
 * power in 2500 Hz.  The noise standard deviation stays at noiseSD and the
 * signal amplitude (zero to peak) is
 *       A = noiseSD * sqrt(10000 * SNR / fs)    (SNR as a power ratio)
 * Clean copy needs about 10 dB of SNR in the detection bandwidth, roughly
 * 2/dot Hz: near -9 dB at 20 WPM, -6 dB at 40 WPM and -13 dB at 8 WPM.
 * The extras/CWDecoderTest harness on a PC does the same with any fist.
 *
 * The s command also gives the SNR in narrower bandwidths, which say more
 * about how hard a signal is to copy.  For a dot of length T seconds:
 *   - The matched filter for a dot is a T-second integration (its
 *     frequency response is a sinc).  Its noise bandwidth is 1/T Hz.
 *   - SNR in 1/T Hz = SNR(2500) * 2500 * T.  This is the dot's E/N0.
 *   - At the peak of the matched filter's output, the SNR is 2E/N0,
 *     3 dB more.  This is the best that any detector can do for one dot.
 *   - The decoder actually integrates about half a dot (lcTicks of 2 ms),
 *     so it can find the edges.  Its noise bandwidth is about 2/T Hz.
 * The modulator shapes its keying, so its dots are not quite rectangular
 * and the matched filter numbers are slightly optimistic.
 *
 * Serial commands (type, then Enter):
 *   ?          Help and settings
 *   n dB       SNR, dB in 2500 Hz (default 0)
 *   o          Noise on/off
 *   w wpm      Sending speed, 5 to 50 (default 20)
 *   f Hz       Sending frequency (default 620, the decoder looks at 600 +/-100)
 *   t text     Send this text once
 *   x          Repeating test text on/off (default on)
 *   s          Dot length, SNR in the dot bandwidths, decoder status
 *   r          Reset the decoder
 */

#include "Arduino.h"
#include "OpenAudio_ArduinoLibrary.h"
#include "AudioStream_F32.h"
#include <Audio.h>

const float sample_rate_Hz = 48000.0f;
const int   audio_block_samples = 128;
AudioSettings_F32 audio_settings(sample_rate_Hz, audio_block_samples);

radioCWModulator_F32      CWMod1(audio_settings);
AudioSynthGaussian_F32    GaussianWhiteNoise1(audio_settings);
AudioMixer4_F32           mixer4_1(audio_settings);
radioCWDemodulator_F32    CWDemod1(audio_settings);
AudioOutputI2S_F32        audioOutI2S1(audio_settings);
AudioConnection_F32       patchCord1(CWMod1, 0, mixer4_1, 0);
AudioConnection_F32       patchCord2(GaussianWhiteNoise1, 0, mixer4_1, 1);
AudioConnection_F32       patchCord3(mixer4_1, 0, CWDemod1, 0);
AudioConnection_F32       patchCord4(mixer4_1, 0, audioOutI2S1, 0);
AudioConnection_F32       patchCord5(mixer4_1, 0, audioOutI2S1, 1);
AudioControlSGTL5000      sgtl5000_1;

const float noiseSD = 0.05f;
float snr_dB = 0.0f;
bool  noiseOn = true;
bool  repeatText = true;
int   wpm = 20;
float freqHz = 620.0f;
int   column = 0;

const char* testText[] = {
   "CQ CQ CQ DE K7ABC K7ABC K ",
   "K7ABC DE N0XYZ GM UR RST 579 579 NAME AL QTH IOWA HW? K7ABC DE N0XYZ KN ",
   "THE QUICK BROWN FOX JUMPS OVER THE LAZY DOG 1234567890 ",
   "R TNX AL RIG HR IS 100W ANT DIPOLE WX SUNNY 73 SK ",
   };
const int nText = sizeof(testText)/sizeof(testText[0]);
int nextText = 0;

char cmd[100];
int  cmdLen = 0;

void setLevels(void) {
   float a = noiseSD*sqrtf(10000.0f*powf(10.0f, 0.1f*snr_dB)/sample_rate_Hz);
   CWMod1.amplitude(a);
   GaussianWhiteNoise1.amplitude(noiseOn ? noiseSD : 0.0f);
   }

void printSettings(void) {
   Serial.println();
   Serial.print("SNR ");      Serial.print(snr_dB, 1);
   Serial.print(" dB  noise ");  Serial.print(noiseOn ? "on" : "off");
   Serial.print("  ");        Serial.print(wpm);
   Serial.print(" WPM  ");    Serial.print(freqHz, 0);
   Serial.print(" Hz  repeat ");  Serial.println(repeatText ? "on" : "off");
   column = 0;
   }

// Dot length in ms, as the modulator sets it.  setCWSpeedWPM() rounds up to
// the next speed in its table tCW[] (radioCWModulator_F32.h), which at low
// speeds is not exactly 1200/wpm.  These are that table's speeds and dots.
const uint8_t modWpm[29] = { 5, 6, 7, 8, 9,10,11,12,13,14,15,16,17,18,19,20,
                            21,22,23,24,25,26,27,28,29,30,35,40,50};
const uint8_t modDot[29] = {150,140,125,120,120,120,110,100,92,86,80,75,70,66,63,60,
                            57,55,52,50,48,47,45,43,41,40,34,30,24};
float dotLength_ms(void) {
   int kk = 0;
   while(kk < 28 && modWpm[kk] < wpm)  kk++;
   return (float)modDot[kk];
   }

void printSignal(void) {
   float T = 0.001f*dotLength_ms();      // Dot length, s
   float bw = 1.0f/T;                    // Matched filter noise bandwidth, Hz
   float snrDot = snr_dB + 10.0f*log10f(2500.0f*T);
   cwStatus st;
   CWDemod1.getStatus(&st);
   float Tdet = 0.002f*st.lcTicks;       // Decoder's integration, s
   Serial.print("Sent: dot ");          Serial.print(1000.0f*T, 0);
   Serial.print(" ms   SNR ");          Serial.print(snr_dB, 1);
   Serial.println(" dB in 2500 Hz");
   Serial.print("Dot matched filter: noise BW ");  Serial.print(bw, 1);
   Serial.print(" Hz   SNR ");          Serial.print(snrDot, 1);
   Serial.print(" dB (E/N0)   peak ");  Serial.print(snrDot + 3.01f, 1);
   Serial.println(" dB (2E/N0)");
   if(st.state == CWD_STATE_TRACK && Tdet > 0.0f)
      {
      Serial.print("Decoder filter:     ");  Serial.print(1000.0f*Tdet, 0);
      Serial.print(" ms, noise BW ");    Serial.print(1.0f/Tdet, 1);
      Serial.print(" Hz   SNR ");        Serial.print(snr_dB + 10.0f*log10f(2500.0f*Tdet), 1);
      Serial.println(" dB");
      }
   }

void printHelp(void) {
   Serial.println();
   Serial.println("CWLoopback.ino  Test Only, Not for over-the-air use");
   Serial.println("? help  n dB SNR  o noise  w wpm  f Hz  t text  x repeat  s status  r reset");
   printSettings();
   }

void sendText(const char* s) {
   static char buf[100];
   strncpy(buf, s, sizeof(buf) - 1);
   buf[sizeof(buf) - 1] = 0;
   if(CWMod1.sendStringCW(buf))
      {
      Serial.println();
      Serial.print("SENT: ");  Serial.println(buf);
      Serial.print("READ: ");
      column = 6;
      }
   }

void doCommand(void) {
   char c = cmd[0];
   char* arg = cmd + 1;
   while(*arg == ' ')  arg++;
   if(c == '?')       printHelp();
   else if(c == 'n')  { snr_dB = atof(arg);  setLevels();  printSettings(); }
   else if(c == 'o')  { noiseOn = !noiseOn;  setLevels();  printSettings(); }
   else if(c == 'w')  { wpm = constrain(atoi(arg), 5, 50);  CWMod1.setCWSpeedWPM(wpm);  printSettings(); }
   else if(c == 'f')  { freqHz = atof(arg);  CWMod1.setFrequency(freqHz);  printSettings(); }
   else if(c == 't')  sendText(arg);
   else if(c == 'x')  { repeatText = !repeatText;  printSettings(); }
   else if(c == 's')  { Serial.println();  printSignal();  CWDemod1.printStatus();  column = 0; }
   else if(c == 'r')  { CWDemod1.reset();  Serial.println();  Serial.println("Decoder reset");  column = 0; }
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
   AudioMemory_F32(30, audio_settings);
   sgtl5000_1.enable();
   sgtl5000_1.volume(0.4f);
   mixer4_1.gain(0, 1.0f);
   mixer4_1.gain(1, 1.0f);
   CWMod1.setSampleRate_Hz(sample_rate_Hz);
   CWMod1.setCWSpeedWPM(wpm);
   CWMod1.setFrequency(freqHz);
   setLevels();
   CWDemod1.setPitch(600.0f, 100.0f);
   printHelp();
   }

void loop(void) {
   readCommands();
   // Next test text when the modulator has taken all of the last one
   if(repeatText && CWMod1.getBufferSpace() >= 512)
      {
      sendText(testText[nextText]);
      nextText = (nextText + 1) % nText;
      }
   // available() also runs the decoder, so call it often
   while(CWDemod1.available())
      {
      char c = (char)CWDemod1.read();
      if(c == ' ' && column > 70)  { Serial.println();  Serial.print("      ");  column = 6;  continue; }
      Serial.print(c);
      column++;
      }
   }
