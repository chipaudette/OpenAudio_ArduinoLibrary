/*
 * Q65TransmitFading.ino     TEST ONLY
 *
 * Transmits WSJT-X Q65 messages using RadioQ65ModulatorFading_F32, which
 * adds Rayleigh fading with Doppler spread, as for a microwave signal
 * scattered from an aircraft.  Gaussian white noise from
 * AudioSynthGaussian_F32 is added at a set signal-to-noise ratio.
 * Based on Q65TransmitNoise.ino.
 *
 * Includes a spectrum analyzer of the output, printed to the Serial
 * Monitor for cut and paste.  See SPECTRUM ANALYZER below.
 * Output is on both I2S channels (Teensy Audio Adaptor, SGTL5000).
 * This INO is in the public domain.
 *
 * SNR is as defined by WSJT: signal power divided by the noise power in
 * a 2500 Hz bandwidth.  It is adjustable from -30 to 0 dB.
 *
 * SNR calibration.  AudioSynthGaussian_F32 makes white noise with standard
 * deviation sd, so its power sd^2 is spread evenly from 0 to fs/2.  The
 * noise power in 2500 Hz is then  Pn = sd^2 * 2500/(fs/2).  The Q65 signal
 * is constant amplitude, so for peak amplitude A its power is Ps = A^2/2.
 * Setting Ps/Pn = SNR gives
 *       A = sd * sqrt(10000 * SNR / fs)       (SNR as a power ratio)
 * The noise level stays fixed at noiseSD and the signal amplitude is set
 * from the SNR.  At 48 kHz and noiseSD = 0.1, A = 0.0456 for 0 dB and
 * 0.00144 for -30 dB.  The noise peak never exceeds 6*sd (it is the
 * sum of 12 uniform samples), so the output cannot clip for sd up to 0.15.
 *
 * With fading, the SNR is the average SNR: the average of |g|^2 is 1.
 *
 * Noise is on whether or not a message is being sent, as on a real band.
 *
 * Fading defaults: Gaussian Doppler spectrum, 10 Hz wide at half power,
 * pure Rayleigh (K=0), no Doppler offset or drift.  Fading settings
 * that change the filter (spread, shape) are refused while transmitting.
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
 *   q w e r   T/R period 15, 30, 60, 120 s
 *   + -       Sync tone frequency up/down 50 Hz
 *   x         Cancel the current transmission
 *   i         Print modulator information
 *   > <       SNR up/down 1 dB
 *   ] [       SNR up/down 5 dB
 *   s<n>      Set SNR to n dB, for example s-24
 *   n         Toggle noise on/off (signal level is unchanged)
 *   d<n>      Doppler spread, Hz, 0 to 50, e.g. d10 or d2.5  (0 = no fading)
 *   g         Toggle spread shape, Gaussian / Lorentzian (WSJT-X q65sim)
 *   k<n>      Rician K factor, e.g. k0 (Rayleigh) or k3
 *   o<n>      Doppler offset, Hz, e.g. o-25
 *   p<n>      Doppler drift, Hz/s, e.g. p0.5
 *   f         Print fading information
 *   a<n>      Spectrum: average n FFTs starting now, e.g. a1 or a20.
 *             a0 (or a alone) averages over the whole of the next
 *             transmission; transmit must be on (t).
 *   c         Spectrum source: signal + noise (default) or signal only
 *   l<n>      Spectrum printout lowest frequency, Hz, e.g. l800
 *   h<n>      Spectrum printout highest frequency, Hz, e.g. h1400
 *   b         Spectrum window: Hann (default) or Blackman-Harris
 *
 * SPECTRUM ANALYZER
 * The output (or the modulator alone) is copied by AudioRecordQueue_F32
 * into loop(), decimated by D = fs/6000 (8 at 48 kHz) to 6 kHz with a
 * 241-tap Kaiser FIR low-pass (flat to 2.4 kHz, > 80 dB down from 3.6 kHz,
 * so nothing aliases below 2.4 kHz), and analyzed by a 4096-point FFT
 * with a Hann or Blackman-Harris window.  Bins are 6000/4096 = 1.465 Hz
 * apart.  One FFT covers 0.683 s.  Averages use 50% overlap (Welch), so n averages take
 * (n+1)*0.341 s.  The FFT runs in loop(), not in the audio interrupt.
 *
 * Printout, between "# Q65 SPECTRUM START" and "# Q65 SPECTRUM END":
 *    frequency_Hz <tab> power_dB
 * Lines starting with # are comments (header and summary).  Power is
 * per bin, dB relative to a sine wave of amplitude 1.0, so a steady sine
 * of amplitude A reads 20*log10(A) dB at its peak (less up to 1.42 dB
 * Hann, 0.83 dB Blackman-Harris, for a tone between bins).
 *
 * Windows, selected with b:
 *   Hann              Sidelobes -31 dB, falling 18 dB/octave.  Main lobe
 *                     +/-2 bins.  Noise bandwidth (ENBW) 1.50 bins.
 *   Blackman-Harris   4-term, minimum sidelobe, -92 dB.  Main lobe
 *                     +/-4 bins (+/-5.9 Hz).  ENBW 2.00 bins.
 * The ENBW is calculated from the window in use, and the levels and
 * SNR summary allow for it.
 *
 * The summary gives the noise in 2500 Hz and the SNR measured from the
 * spectrum.  The signal band is the Q65 bandwidth, plus Doppler offset
 * and drift, plus 25 Hz each side.  The noise is the average of the bins
 * from 200 to 2400 Hz outside that band.  For a meaningful SNR the
 * signal must be on for the whole average, so use a0.
 */

#include "Arduino.h"
#include "OpenAudio_ArduinoLibrary.h"
#include "AudioStream_F32.h"
#include <Audio.h>
#include "arm_math.h"
#include "arm_const_structs.h"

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
AudioRecordQueue_F32    queueOut(audio_settings);   // Signal + noise
AudioRecordQueue_F32    queueSig(audio_settings);   // Signal only
AudioConnection_F32     patchCord5(mixer4_1, 0, queueOut, 0);
AudioConnection_F32     patchCord6(Q65Mod1, 0, queueSig, 0);
AudioControlSGTL5000    sgtl5000_1;

// Noise standard deviation.  The SNR calculation uses this value, so it
// can be changed without breaking the calibration.  Keep it at 0.15 or
// less to avoid clipping.
const float noiseSD = 0.1f;

const float snrMin_dB = -30.0f;
const float snrMax_dB =   0.0f;
float snr_dB = -10.0f;
bool  noiseOn = true;

char messages[4][38] = {
   "CQ W7PUA CN84",
   "W7PUA W9XYZ EN37",
   "W9XYZ W7PUA -15",
   "W7PUA W9XYZ RR73" };
int  msgNum = 0;
bool txEnable = false;

uint32_t clockBase_ms = 0;        // millis() at clock zero
int32_t  lastPeriodSent = -1;

// ---------------- Spectrum analyzer ----------------
#define FFT_N         4096
#define DEC_TAPS_MAX  481             // 30*D + 1, D up to 16 (96 kHz)
#define WIN_HANN      0
#define WIN_BH        1
float    winENBW = 1.5f;              // Equivalent noise bandwidth, bins
int      winType = WIN_HANN;

int      decimD = 8;                  // Decimation factor
int      decTaps = 241;
float    fsDec = 6000.0f;             // Decimated sample rate
float    binHz = 6000.0f/FFT_N;
float    hDec[DEC_TAPS_MAX];          // Decimation FIR, sum = 1
float    xHist[2*DEC_TAPS_MAX];       // Input history, doubled to avoid wrap
int      xIdx = 0;
int      decPhase = 0;
int      decSkip = 0;                 // Filter warm-up outputs to discard
float    dRing[FFT_N];                // Decimated samples, circular
int      dIdx = 0;
uint32_t dCount = 0;                  // Decimated samples since start
uint32_t dSinceFFT = 0;
float    fftWin[FFT_N];
float    winSum = 0.0f;
float    fftBuf[2*FFT_N];             // Complex, interleaved
float    psdAcc[FFT_N/2 + 1];         // One-sided power, accumulated
int      nAveTarget = 1;              // 0 = whole next transmission
int      nAveDone = 0;
bool     specActive = false;          // Capturing now
bool     specArmed = false;           // Waiting for next transmission (a0)
bool     specTxSeen = false;          // a0: the transmission has started
bool     specSigOnly = false;         // Source: false = signal + noise
float    specLow_Hz = 0.0f;
float    specHigh_Hz = 2400.0f;
AudioRecordQueue_F32* pQueue = &queueOut;

void printSpectrum(void);

// Zero order modified Bessel function, for the Kaiser window
float besselI0(float x) {
   float sum = 1.0f, term = 1.0f, q = 0.25f*x*x;
   for(int k=1; k<40; k++)
      {
      term *= q/(float)(k*k);
      sum += term;
      if(term < 1.0e-9f*sum) break;
      }
   return sum;
   }

// Fill fftWin[] for the selected window, and find its sum and ENBW
void setWindow(int _type) {
   winType = _type;
   double s1 = 0.0, s2 = 0.0;
   for(int n=0; n<FFT_N; n++)
      {
      float x = 2.0f*PI*(float)n/(float)FFT_N;
      if(winType == WIN_BH)    // 4-term Blackman-Harris, -92 dB sidelobes
         fftWin[n] = 0.35875f - 0.48829f*cosf(x) + 0.14128f*cosf(2.0f*x)
                     - 0.01168f*cosf(3.0f*x);
      else                     // Hann
         fftWin[n] = 0.5f*(1.0f - cosf(x));
      s1 += fftWin[n];
      s2 += fftWin[n]*fftWin[n];
      }
   winSum = (float)s1;
   winENBW = (float)((double)FFT_N*s2/(s1*s1));
   }

const char* windowName(void) {
   return (winType == WIN_BH) ? "Blackman-Harris" : "Hann";
   }

// Design the decimation filter and FFT window.  Call once in setup().
void setupSpectrum(void) {
   decimD = (int)(0.5f + sample_rate_Hz/6000.0f);
   if(decimD < 1)  decimD = 1;
   if(decimD > 16) decimD = 16;
   decTaps = 30*decimD + 1;
   fsDec = sample_rate_Hz/(float)decimD;
   binHz = fsDec/(float)FFT_N;
   // Kaiser windowed sinc, cutoff midway between 2400 Hz and the
   // frequency that aliases onto 2400 Hz (fsDec - 2400).  80 dB, beta 7.86
   float fc = 0.5f*fsDec/sample_rate_Hz;          // Cycles per sample
   float beta = 7.857f;
   float i0b = besselI0(beta);
   int m = (decTaps - 1)/2;
   float sum = 0.0f;
   for(int n=0; n<decTaps; n++)
      {
      float t = (float)(n - m);
      float sinc = (n == m) ? 2.0f*fc : sinf(2.0f*PI*fc*t)/(PI*t);
      float r = t/(float)m;
      hDec[n] = sinc*besselI0(beta*sqrtf(1.0f - r*r))/i0b;
      sum += hDec[n];
      }
   for(int n=0; n<decTaps; n++)
      hDec[n] /= sum;                              // Unity gain at DC
   setWindow(winType);
   }

// Start a capture.  The queue stays off except while capturing.
void startSpectrum(void) {
   for(int n=0; n<2*decTaps; n++)  xHist[n] = 0.0f;
   for(int n=0; n<=FFT_N/2; n++)   psdAcc[n] = 0.0f;
   xIdx = 0;  decPhase = 0;  dIdx = 0;  dCount = 0;  dSinceFFT = 0;
   decSkip = decTaps/decimD + 1;
   nAveDone = 0;
   pQueue = specSigOnly ? &queueSig : &queueOut;
   pQueue->begin();
   specActive = true;
   }

void stopSpectrum(void) {
   pQueue->end();
   pQueue->clear();
   specActive = false;
   }

// One FFT of the latest FFT_N decimated samples, added to psdAcc[]
void doFFT(void) {
   int j = dIdx;                       // Oldest sample
   for(int n=0; n<FFT_N; n++)
      {
      fftBuf[2*n] = dRing[j]*fftWin[n];
      fftBuf[2*n + 1] = 0.0f;
      if(++j >= FFT_N) j = 0;
      }
   arm_cfft_f32(&arm_cfft_sR_f32_len4096, fftBuf, 0, 1);
   // One-sided power per bin, scaled so a sine of amplitude A at a bin
   // center gives A^2/2
   float k = 2.0f/(winSum*winSum);
   for(int b=0; b<=FFT_N/2; b++)
      {
      float re = fftBuf[2*b], im = fftBuf[2*b + 1];
      float p = (re*re + im*im)*k;
      if(b == 0 || b == FFT_N/2)  p *= 0.5f;
      psdAcc[b] += p;
      }
   nAveDone++;
   }

// Called from loop(): decimate any new audio and run FFTs as needed
void serviceSpectrum(void) {
   while(specActive && pQueue->available() > 0)
      {
      if(pQueue->available() >= 50)
         Serial.println("# Warning: record queue nearly full, data may be lost");
      float* p = pQueue->readBuffer();
      for(int i=0; i<audio_block_samples; i++)
         {
         xHist[xIdx] = p[i];
         xHist[xIdx + decTaps] = p[i];
         if(++xIdx >= decTaps)  xIdx = 0;
         if(++decPhase < decimD)  continue;
         decPhase = 0;
         // Polyphase: filter output only at the decimated rate.  The
         // taps are symmetric so the order of history does not matter.
         float y = 0.0f;
         float* px = &xHist[xIdx];
         for(int k=0; k<decTaps; k++)
            y += hDec[k]*px[k];
         if(decSkip > 0)  { decSkip--;  continue; }
         dRing[dIdx] = y;
         if(++dIdx >= FFT_N)  dIdx = 0;
         dCount++;
         if(dCount == FFT_N)                 // First full buffer
            {
            dSinceFFT = 0;
            doFFT();
            }
         else if(dCount > FFT_N && ++dSinceFFT >= FFT_N/2)  // 50% overlap
            {
            dSinceFFT = 0;
            doFFT();
            }
         }
      pQueue->freeBuffer();
      if(nAveTarget > 0 && nAveDone >= nAveTarget)
         {
         stopSpectrum();
         printSpectrum();
         }
      }
   }

float dB10(float x)  { return (x > 1.0e-30f) ? 10.0f*log10f(x) : -300.0f; }

void printSpectrum(void) {
   if(nAveDone < 1)
      {
      Serial.println("# Spectrum: no FFT completed, capture too short");
      return;
      }
   char name[12];
   Q65Mod1.getModeName(name);
   float ave = 1.0f/(float)nAveDone;
   float ref = 0.5f;                   // Power of a sine of amplitude 1.0
   // Expected noise per bin from the noise generator setting
   float noiseBinExp = noiseOn ? noiseSD*noiseSD/(0.5f*sample_rate_Hz)*binHz*winENBW : 0.0f;

   Serial.println("# Q65 SPECTRUM START");
   Serial.printf("# Mode %s  f0 %.1f Hz  set SNR %.1f dB  spread %.2f Hz %s  K %.2f  offset %.2f Hz  drift %.3f Hz/s\n",
      name, Q65Mod1.getSyncFrequency(), snr_dB, Q65Mod1.getDopplerSpread_Hz(),
      Q65Mod1.getSpreadShape()==Q65_SPREAD_GAUSS ? "Gaussian" : "Lorentzian",
      Q65Mod1.getRicianK(), Q65Mod1.getDopplerOffset_Hz(), Q65Mod1.getDopplerRate_HzPerSec());
   Serial.printf("# Source %s  noise %s  averages %d  fs %.1f Hz  bin %.4f Hz  %s window ENBW %.2f bins\n",
      specSigOnly ? "signal only" : "signal+noise", noiseOn ? "ON" : "OFF",
      nAveDone, fsDec, binHz, windowName(), winENBW);
   Serial.printf("# Power per bin, dB re sine of amplitude 1.0. Expected noise per bin %.2f dB\n",
      dB10(noiseBinExp/ref));
   Serial.println("# freq_Hz\tdB");
   int bLo = (int)(specLow_Hz/binHz);
   int bHi = (int)(specHigh_Hz/binHz + 0.5f);
   if(bLo < 0) bLo = 0;
   if(bHi > FFT_N/2) bHi = FFT_N/2;
   for(int b=bLo; b<=bHi; b++)
      Serial.printf("%.3f\t%.2f\n", (float)b*binHz, dB10(psdAcc[b]*ave/ref));

   // Signal band, allowing for Doppler offset and drift
   float off1 = Q65Mod1.getDopplerOffset_Hz();
   float off2 = off1 + Q65Mod1.getDopplerRate_HzPerSec()*Q65Mod1.getTxDuration_s();
   float fLo = Q65Mod1.getSyncFrequency() + fminf(off1, off2) - 25.0f;
   float fHi = Q65Mod1.getSyncFrequency() + fmaxf(off1, off2) + Q65Mod1.getBandwidth_Hz() + 25.0f;
   float nSum = 0.0f, sSum = 0.0f;
   int nCount = 0, sCount = 0;
   for(int b=0; b<=FFT_N/2; b++)
      {
      float f = (float)b*binHz;
      float p = psdAcc[b]*ave;
      if(f >= fLo && f <= fHi)            { sSum += p;  sCount++; }
      else if(f >= 200.0f && f <= 2400.0f) { nSum += p;  nCount++; }
      }
   float noiseBin = (nCount > 0) ? nSum/(float)nCount : 0.0f;
   float noise2500 = noiseBin/(winENBW*binHz)*2500.0f;
   float sigPower = (sSum - noiseBin*(float)sCount)/winENBW;
   float noise2500Exp = noiseSD*noiseSD*2500.0f/(0.5f*sample_rate_Hz);
   Serial.printf("# Signal band %.1f to %.1f Hz. Noise from %d bins 200-2400 Hz outside it\n", fLo, fHi, nCount);
   Serial.printf("# Noise in 2500 Hz: measured %.2f dB, expected %.2f dB (re sine amplitude 1.0)\n",
      dB10(noise2500/ref), noiseOn ? dB10(noise2500Exp/ref) : -300.0f);
   Serial.printf("# Signal power: %.2f dB re sine amplitude 1.0 (steady signal expected %.2f dB)\n",
      dB10(sigPower/ref), dB10(0.5f*Q65Mod1.getAmplitude()*Q65Mod1.getAmplitude()/ref));
   if(noise2500 > 0.0f && sigPower > 0.0f)
      Serial.printf("# Measured SNR in 2500 Hz: %.2f dB  (set %.1f dB)\n", dB10(sigPower/noise2500), snr_dB);
   else
      Serial.println("# Measured SNR: not available (no noise, or signal below noise estimate)");
   Serial.println("# Q65 SPECTRUM END");
   }

// Set the signal amplitude for the SNR in a 2500 Hz bandwidth
void setSNR(float _snr_dB) {
   if(_snr_dB < snrMin_dB) _snr_dB = snrMin_dB;
   if(_snr_dB > snrMax_dB) _snr_dB = snrMax_dB;
   snr_dB = _snr_dB;
   float snrRatio = powf(10.0f, 0.1f*snr_dB);
   Q65Mod1.amplitude(noiseSD*sqrtf(10000.0f*snrRatio/sample_rate_Hz));
   }

void setNoise(bool _on) {
   noiseOn = _on;
   GaussianWhiteNoise1.amplitude(noiseOn ? noiseSD : 0.0f);
   }

void printSettings(void) {
   char name[12];
   Q65Mod1.getModeName(name);
   Serial.print("Mode: ");        Serial.print(name);
   Serial.print("  Sync f0: ");   Serial.print(Q65Mod1.getSyncFrequency(), 1);
   Serial.print(" Hz  Spacing: ");Serial.print(Q65Mod1.getToneSpacing_Hz(), 3);
   Serial.print(" Hz  BW: ");     Serial.print(Q65Mod1.getBandwidth_Hz(), 1);
   Serial.print(" Hz  Tx time: ");Serial.print(Q65Mod1.getTxDuration_s(), 2);
   Serial.println(" s");
   Serial.print("SNR: ");         Serial.print(snr_dB, 1);
   Serial.print(" dB in 2500 Hz  Signal amplitude: ");
   Serial.print(Q65Mod1.getAmplitude(), 6);
   Serial.print("  Noise ");      Serial.println(noiseOn ? "ON" : "OFF");
   Serial.print("Fading: spread "); Serial.print(Q65Mod1.getDopplerSpread_Hz(), 2);
   Serial.print(Q65Mod1.getSpreadShape()==Q65_SPREAD_GAUSS ? " Hz Gaussian" : " Hz Lorentzian");
   Serial.print("  K ");          Serial.print(Q65Mod1.getRicianK(), 2);
   Serial.print("  offset ");     Serial.print(Q65Mod1.getDopplerOffset_Hz(), 2);
   Serial.print(" Hz  drift ");   Serial.print(Q65Mod1.getDopplerRate_HzPerSec(), 3);
   Serial.println(" Hz/s");
   Serial.print("Message ");      Serial.print(msgNum);
   Serial.print(": ");            Serial.println(messages[msgNum]);
   Serial.print("Transmit ");     Serial.println(txEnable ? "ON" : "OFF");
   Serial.print("Spectrum source: "); Serial.print(specSigOnly ? "signal only" : "signal + noise");
   Serial.print("  printout ");   Serial.print(specLow_Hz, 0);
   Serial.print(" to ");          Serial.print(specHigh_Hz, 0);
   Serial.print(" Hz  window ");  Serial.println(windowName());
   }

void printHelp(void) {
   Serial.println("? help  = zero clock  t tx on/off  0-3 message  A-E submode");
   Serial.println("q/w/e/r period 15/30/60/120  +/- freq  x cancel  i info");
   Serial.println("> < SNR +/-1 dB  ] [ SNR +/-5 dB  s<n> set SNR (e.g. s-24)  n noise on/off");
   Serial.println("d<n> spread Hz  g shape  k<n> Rician K  o<n> offset Hz  p<n> drift Hz/s  f fading info");
   Serial.println("a<n> spectrum, n averages (a0 = next whole Tx)  c source  l<n> h<n> printout range Hz  b window");
   printSettings();
   }

void setup(void) {
   Serial.begin(9600);  delay(500);
   Serial.println("Q65TransmitFading.ino  TEST ONLY");
   AudioMemory_F32(70, audio_settings);   // Record queue can hold up to 52 blocks
   AudioMemory(10);
   sgtl5000_1.enable();

   mixer4_1.gain(0, 1.0f);    // Noise
   mixer4_1.gain(1, 1.0f);    // Q65 signal

   Q65Mod1.setPeriod(30);
   Q65Mod1.setSubmode('A');
   Q65Mod1.setSyncFrequency(1000.0f);
   Q65Mod1.setRampTime_ms(20.0f);
   Q65Mod1.setDopplerSpread_Hz(10.0f);
   Q65Mod1.setSpreadShape(Q65_SPREAD_GAUSS);
   Q65Mod1.setRicianK(0.0f);
   Q65Mod1.setDopplerOffset_Hz(0.0f);
   Q65Mod1.setDopplerRate_HzPerSec(0.0f);
   setSNR(snr_dB);
   setNoise(true);
   setupSpectrum();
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
      else if(c == '>')               { setSNR(snr_dB + 1.0f); printSettings(); }
      else if(c == '<')               { setSNR(snr_dB - 1.0f); printSettings(); }
      else if(c == ']')               { setSNR(snr_dB + 5.0f); printSettings(); }
      else if(c == '[')               { setSNR(snr_dB - 5.0f); printSettings(); }
      else if(c == 's')               { setSNR((float)Serial.parseInt()); printSettings(); }
      else if(c == 'n')               { setNoise(!noiseOn); printSettings(); }
      else if(c == 'd')               { if(!Q65Mod1.setDopplerSpread_Hz(Serial.parseFloat()))
                                           Serial.println("Busy, change not made");
                                        printSettings(); }
      else if(c == 'g')               { if(!Q65Mod1.setSpreadShape(Q65Mod1.getSpreadShape()==Q65_SPREAD_GAUSS ?
                                                 Q65_SPREAD_LORENTZ : Q65_SPREAD_GAUSS))
                                           Serial.println("Busy, change not made");
                                        printSettings(); }
      else if(c == 'k')               { Q65Mod1.setRicianK(Serial.parseFloat()); printSettings(); }
      else if(c == 'o')               { Q65Mod1.setDopplerOffset_Hz(Serial.parseFloat()); printSettings(); }
      else if(c == 'p')               { Q65Mod1.setDopplerRate_HzPerSec(Serial.parseFloat()); printSettings(); }
      else if(c == 'f')               Q65Mod1.printQ65FadingInfo();
      else if(c == 'a')
         {
         int n = Serial.parseInt();
         if(n < 0)    n = 1;
         if(n > 1000) n = 1000;
         if(specActive) stopSpectrum();
         nAveTarget = n;
         if(n == 0)
            {
            specArmed = true;
            specTxSeen = false;
            Serial.println("# Spectrum armed: averaging over the next transmission");
            }
         else
            {
            specArmed = false;
            Serial.printf("# Spectrum: %d averages, %.1f s\n", n, (float)(n + 1)*0.5f*FFT_N/fsDec);
            startSpectrum();
            }
         }
      else if(c == 'c')               { if(!specActive) specSigOnly = !specSigOnly;
                                        else Serial.println("Busy, change not made");
                                        printSettings(); }
      else if(c == 'l')               { specLow_Hz = Serial.parseFloat(); printSettings(); }
      else if(c == 'h')               { specHigh_Hz = Serial.parseFloat(); printSettings(); }
      else if(c == 'b')               { if(!specActive) setWindow(winType==WIN_HANN ? WIN_BH : WIN_HANN);
                                        else Serial.println("Busy, change not made");
                                        printSettings(); }
      else if((c >= 'A' && c <= 'E') || c=='q' || c=='w' || c=='e' || c=='r')
         {
         bool ok;
         if(c == 'q')       ok = Q65Mod1.setPeriod(15);
         else if(c == 'w')  ok = Q65Mod1.setPeriod(30);
         else if(c == 'e')  ok = Q65Mod1.setPeriod(60);
         else if(c == 'r')  ok = Q65Mod1.setPeriod(120);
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
         && intoPeriod_ms < Q65Mod1.getTxDelay_ms() + 1000UL
         && !Q65Mod1.Q65TransmitBusy())
      {
      // PTT on would go here
      if(specArmed && !specActive)    // a0: start at the transmission
         startSpectrum();
      if(Q65Mod1.sendData(messages[msgNum]))
         {
         lastPeriodSent = periodNum;
         if(specArmed && specActive)  specTxSeen = true;
         Serial.print("Tx: ");  Serial.println(messages[msgNum]);
         }
      }
   
   // Spectrum analyzer
   serviceSpectrum();
   if(specArmed && specActive && specTxSeen && !Q65Mod1.Q65TransmitBusy())
      {
      // a0 mode: transmission has ended
      serviceSpectrum();          // Use any remaining blocks
      if(specActive) stopSpectrum();
      specArmed = false;
      printSpectrum();
      }
   }
