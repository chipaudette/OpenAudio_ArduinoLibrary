/*
 * radioCWDemodulator_F32.h   For the OpenAudio_ArduinoLibrary
 * (floating point audio).  A Morse code (CW) reader.
 *
 * MIT License.  Copyright (c) 2026 Bob Larkin.
 *
 * Permission is hereby granted, free of charge, to any person obtaining a copy
 * of this software and associated documentation files (the "Software"), to deal
 * in the Software without restriction, including without limitation the rights
 * to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
 * copies of the Software, and to permit persons to whom the Software is
 * furnished to do so, subject to the following conditions:
 *
 * The above copyright notice and this permission notice shall be included in
 * all copies or substantial portions of the Software.
 *
 * THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
 * IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
 * FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
 * AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
 * LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
 * OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN
 * THE SOFTWARE.
 *
 * WHAT IT DOES
 * Audio in, text out.  The input is receiver audio with a CW signal near
 * a set pitch (default 600 Hz, searched +/-100 Hz).  Decoded characters
 * go into a circular buffer that the INO reads with available() and
 * read().  A status structure gives the pitch, SNR, speed and the
 * measured timing ("fist") of the sending station.
 *
 * It is meant for real, hand sent Morse as well as machine sent:
 *  - Each station's timing is learned, not assumed: the dot length, the
 *    dash/dot ratio, the element space (separately after a dot and after
 *    a dash, which differ for a bug), the character space and the word
 *    space, and how much each one varies.  Speed is followed quickly and
 *    the ratios slowly, so a change of speed doesn't upset the ratios.
 *    Farnsworth timing (fast characters, long spaces) is learned like any
 *    other: the speed shown is the character speed, and the effective
 *    (overall) speed is given too.
 *  - The key-down probability is not a hard on/off decision.  Element
 *    lengths go to a Viterbi decoder over the Morse code tree, which
 *    picks the most likely reading of the last second or so: dot or dash
 *    for every mark, element, character or word for every space.  Only
 *    real Morse characters are possible, and a light preference for the
 *    characters common in amateur radio text can be turned on or off.
 *    Very short noise hits and dropouts are removed before that.
 *  - A new station is found by its first several marks: after a long gap
 *    (or a jump in pitch) the decoder waits for about 16 marks (or a time
 *    limit), finds the pitch and speed from them, chooses the detection
 *    filter to suit, fits the timing, and only then decodes those same
 *    marks.  The first characters of a new station therefore come out a
 *    few seconds late but are read with that station's own timing.  The
 *    last three stations are remembered by pitch, so a station coming
 *    back in a QSO is picked up after only a few marks.
 *
 * HOW
 *  update(), in the audio interrupt, only mixes the input down to complex
 *  baseband at the set pitch and decimates to 500 samples per second
 *  ("ticks" of about 2 ms).  These go into a 16 s circular buffer.  All
 *  the rest is done by service(), outside the interrupt, which available()
 *  calls, so reading the characters in loop() runs the decoder.  Calling
 *  available() at least every second or so is all that is needed.  The
 *  16 s buffer is what lets the decoder go back and decode a new station
 *  again once it knows its speed and pitch.
 *
 *  Detection: a 256 point FFT of the ticks, averaged, gives the pitch (to
 *  a fraction of a Hz) and a squelch (the peak against the median noise).
 *  The tone is then integrated coherently over about half a dot (2 to 40
 *  ticks), and the edges of each mark are found to a fraction of a tick
 *  at the midpoint between the tracked mark and space levels.
 *
 * CREDITS, for ideas (no code is copied):
 *  - Dr. E. L. Bell's 1970s thesis on machine recognition of hand sent
 *    Morse: the Bayesian view of the sender's timing.
 *  - Mauri Niininen AG1LE, Bayesian Morse decoder work for fldigi (2013-14).
 *  - fldigi's CW decoder, Dave Freese W1HKJ and others: a detection
 *    bandwidth that follows the speed.
 *  - Loftur Jonasson TF3LJ and Frank DD4WH: Morse decoders on the Teensy.
 *
 * INPUT LEVEL is not critical, as levels are tracked; avoid clipping.
 * A narrow receiver CW filter in front helps against strong neighbors,
 * but is not needed.
 *
 * SAMPLE RATES 8 to 192 ksps.  Set with the AudioSettings_F32 constructor
 * or setSampleRate_Hz().
 *
 * MEMORY about 90 kB, most of it the 16 s tick buffer.  Teensy 4.x and 3.6.
 *
 * Example INOs: CWReceive.ino and CWLoopback.ino.  Test harness for the PC:
 * extras/CWDecoderTest.
 */

#ifndef _radioCWDemodulator_f32_h
#define _radioCWDemodulator_f32_h

#include "Arduino.h"
#include "AudioStream_F32.h"
#include "arm_math.h"

// Decoder states, cwStatus.state
#define CWD_STATE_SEARCH    0   // No signal (squelch closed)
#define CWD_STATE_ACQUIRE   1   // Collecting marks of a new station
#define CWD_STATE_TRACK     2   // Decoding

#define CWD_RING_TICKS   8192   // Tick buffer, 2 ms each, 16.4 s.  Power of 2
#define CWD_OUT_SIZE      256   // Output character buffer.  Power of 2
#define CWD_MAX_ELEM      200   // Elements in one acquisition
#define CWD_STEPS         128   // Viterbi window, elements.  Power of 2
#define CWD_MAX_NODES     128   // Morse code tree nodes
#define CWD_PROFILES        3   // Stations remembered
#define CWD_FIR_TAPS       41
#define CWD_MAX_LC         40   // Longest coherent integration, ticks
#define CWD_FFT            256
#define CWD_NCLASS          6   // Timing classes, below

// Timing classes
#define CWD_DOT        0
#define CWD_DASH       1
#define CWD_ESP_DOT    2        // Element space after a dot
#define CWD_ESP_DASH   3        // Element space after a dash
#define CWD_CSP        4        // Character space
#define CWD_WSP        5        // Word space

struct cwStatus {
   uint8_t  state;              // CWD_STATE_SEARCH, _ACQUIRE or _TRACK
   bool     squelchOpen;        // A tone stands above the noise
   float32_t pitch_Hz;          // Measured tone frequency
   float32_t peak_dB;           // Averaged spectrum peak over the noise, dB
   float32_t snr_dB;            // Key down SNR, dB in 2500 Hz (as WSJT-X)
   // Lengths below are in dot units.  A dot unit is half the period of a
   // dot and the space after it, so it doesn't depend on the weight.
   float32_t wpm;               // Character speed, from the dot unit
   float32_t effWpm;            // Overall speed, PARIS, including spacing
   float32_t weight;            // Dot length in dot units; 1 is standard,
                                // more is heavy (long marks, short spaces)
   float32_t dashDot;           // Dash length / dot length
   float32_t elemSpaceDot;      // Element space after a dot
   float32_t elemSpaceDash;     // Element space after a dash
   float32_t charSpace;         // Character space
   float32_t wordSpace;         // Word space
   float32_t markSpread;        // Timing spread of marks, % (1 sigma)
   float32_t spaceSpread;       // Timing spread of element spaces, %
   uint32_t chars;              // Characters decoded since reset
   uint32_t acquisitions;       // Times a station was acquired
   int8_t   profile;            // Remembered station in use, 0-2, -1 none
   uint16_t lcTicks;            // Coherent integration, 2 ms ticks
   };

class radioCWDemodulator_F32 : public AudioStream_F32
{
//GUI: inputs:1, outputs:0  //this line used for automatic generation of GUI node
//GUI: shortName: CWdemod
public:
   radioCWDemodulator_F32(void) : AudioStream_F32(1, inputQueueArray)
      { initDemod(AUDIO_SAMPLE_RATE_EXACT); }
   radioCWDemodulator_F32(const AudioSettings_F32 &settings) :
      AudioStream_F32(1, inputQueueArray)
      { initDemod(settings.sample_rate_Hz); }

   // Sample rate, 8000 to 192000 Hz.  Resets the decoder.
   bool setSampleRate_Hz(float32_t fs_Hz);

   // Expected tone pitch, Hz, and how far either side of it to look for
   // the signal, Hz (10 to 100).  Default 600 and 100.
   void setPitch(float32_t pitch_Hz, float32_t search_Hz = 100.0f);

   // Speed limits, WPM (character speed), 3 to 80.  Default 5 to 60.
   void setSpeedLimits(float32_t minWpm, float32_t maxWpm);

   // Decoding delay, s, 0.3 to 3.  Longer looks further ahead before a
   // character is decided.  Default 1.0.
   void setLatency(float32_t sec)  { latencySec = constrain(sec, 0.3f, 3.0f); }

   // A new station is decoded once nMarks marks and at least minSec
   // seconds have been collected, or after maxSec.  nMarks 8 to 60,
   // minSec 1 to 10, maxSec 2 to 15.  Default 16, 4 and 10.  Shorter
   // starts sooner; longer estimates the speed and timing better.
   void setAcquire(uint16_t nMarks, float32_t minSec, float32_t maxSec)
      { acqMarks = constrain(nMarks, 8, 60);  acqMinSec = constrain(minSec, 1.0f, 10.0f);
        acqMaxSec = constrain(maxSec, 2.0f, 15.0f);
        if(acqMaxSec < acqMinSec)  acqMaxSec = acqMinSec; }

   // A silence this long, s, ends a transmission ("over"); the next marks
   // may be another station.  0.5 to 10, default 1.5.
   void setNewStationGap(float32_t sec)  { newGapSec = constrain(sec, 0.5f, 10.0f); }

   // Weight of the preference for common characters.  0 is off (use for
   // random code groups), 1 normal, up to 3.  Default 1.
   void setLanguageWeight(float32_t w)  { langWeight = constrain(w, 0.0f, 3.0f); }

   // How fast the timing of the station being copied is followed, relative
   // to normal.  0.1 to 3, default 1.  Faster suits an uneven fist on a good
   // signal; slower keeps noise from pulling the timing of a weak one.
   void setAdaptation(float32_t rate)  { adaptRate = constrain(rate, 0.1f, 3.0f); }

   // Least character space that will be learned, in dots.  Standard is 3.
   // 0 to 3, default 0 (no limit but the usual 1.5 element spaces).  About
   // 2.3 keeps a weak, well sent signal from being fitted with spaces that
   // are much too short, which breaks up every character.  Use 0 for
   // operators who run their characters together.
   void setMinCharSpace(float32_t dots)  { minCharSp = constrain(dots, 0.0f, 3.0f); }

   // Squelch: spectrum peak needed over the noise, dB.  0 decodes always.
   // Default 6.
   void setSquelch(float32_t dB)  { squelch_dB = constrain(dB, 0.0f, 30.0f); }

   // Least mark/space contrast to start decoding a station, dB, measured
   // in the detection bandwidth (about 2/dot Hz).  Noise alone reads about
   // 6 dB on this measure, and 8.5 is about 8 dB of real SNR in that
   // bandwidth.  Below that the copy would be mostly guesswork, for a
   // person or a machine.  0 to 20, default 8.5.
   void setMinSNR(float32_t dB)  { minInBand_dB = constrain(dB, 0.0f, 20.0f); }

   // Prosigns as "<AR>" (false, default) or one character (true):
   // AR '+', BT '=', KN '(', AS '&', SK '%', HH '#'
   void setProsignChars(bool b)  { prosignChars = b; }

   // Clear everything: buffers, stations, the output.
   void reset(void);

   // Characters waiting.  Also runs the decoder (service()).
   int available(void);
   // Next character, or -1 if none
   int read(void);

   // The decoding work.  available() and getStatus() call it; call it
   // directly if those are not called often.
   void service(void);

   void getStatus(cwStatus* s);
   void printStatus(void);

   virtual void update(void);

private:
   struct cwdElem  { float32_t dur; uint32_t end; uint8_t mark; uint8_t open; float32_t q; };
   struct cwdModel { float32_t s; float32_t r[CWD_NCLASS]; float32_t sig[CWD_NCLASS]; };
   struct cwdNode  { int16_t child[2]; int16_t tok; uint8_t last; uint8_t depth; };
   struct cwdProfile { bool valid; float32_t df; cwdModel m; uint32_t used; };
   // The detector: tick stream to marks and spaces.  It is re-run over the
   // tick buffer when a station is acquired, so its state is all in here.
   struct cwdDet {
      float32_t df;               // Frequency offset from the set pitch, Hz
      float32_t rc, rs, dc, ds;   // Rotation phasor and step
      int       lc;               // Coherent integration, ticks
      float32_t bi[CWD_MAX_LC], bq[CWD_MAX_LC];
      int       bix;
      float32_t si, sq;
      float32_t pm, pn;           // Mean square, mark and space
      bool      key;
      float32_t runStart;         // Tick of the last edge (fractional)
      float32_t lastA;
      uint32_t  tick;             // Next tick to be processed
      uint32_t  nTicks;           // Ticks since a level reset
      bool      openSent;
      float32_t longTicks;        // Space emitted as "open" after this
      uint32_t  marks;
      float32_t tCross;           // Tick the midpoint was crossed, -1 none
      float32_t sumP;             // Power summed over the current mark
      uint32_t  nP;
      };

   audio_block_f32_t *inputQueueArray[1];

   // ---- update(), interrupt side ----
   float32_t sampleRate_Hz;
   float32_t pitch, searchHz;
   int       dec1;                // Samples per 1 kHz output
   float32_t ncoC, ncoS, ncoDC, ncoDS;
   float32_t accI, accQ;
   int       accN;
   float32_t firI[CWD_FIR_TAPS], firQ[CWD_FIR_TAPS];
   int       firIdx, firPhase;
   float32_t firH[CWD_FIR_TAPS];
   float32_t firG2;               // Noise gain of the FIR
   float32_t ringI[CWD_RING_TICKS], ringQ[CWD_RING_TICKS];
   volatile uint32_t ringHead;    // Ticks written, total
   float32_t tickSec;

   // ---- service() side ----
   uint32_t  procTick;            // Next tick for service()
   uint8_t   state;
   cwdDet    det;
   cwdModel  model;
   bool      modelValid;
   cwdProfile prof[CWD_PROFILES];
   int8_t    curProf;
   uint32_t  useCounter;

   // Spectrum
   float32_t fftRe[CWD_FFT], fftIm[CWD_FFT], twC[CWD_FFT/2], twS[CWD_FFT/2];
   float32_t hann[CWD_FFT];
   float32_t pAvg[CWD_FFT];
   bool      pAvgInit;
   uint16_t  nFrames;
   uint32_t  nextFFT;
   float32_t peakdB, peakDf;
   bool      sqOpen;
   uint32_t  sqClosedTick;

   // SNR measurement: power sums and counts, space [0] and mark [1]
   float32_t snrSum[2], snrN[2];
   int       jumpCount;

   // Acquisition
   uint32_t  acqStart, acqStartTick;
   uint32_t  acqMarkBase;
   bool      fastTried;

   // Glitch filter between the detector and the decoder
   cwdElem   gq[4];
   int       gqn;

   // Viterbi decoder
   cwdNode   nodes[CWD_MAX_NODES];
   int       nNodes;
   float32_t tokLogP[64];
   const char* tokStr[64];
   int       nTok;
   float32_t V[CWD_MAX_NODES], Vn[CWD_MAX_NODES];
   uint8_t   bp[CWD_STEPS][CWD_MAX_NODES];
   cwdElem   stepEl[CWD_STEPS];
   uint32_t  stepCount, commitCount;
   uint8_t   lastState;
   bool      lastWasSpace;
   uint8_t   path[CWD_STEPS];

   // Output
   char      outBuf[CWD_OUT_SIZE];
   volatile uint16_t outHead, outTail;
   uint32_t  nChars, nAcq;

   // Settings
   float32_t minWpm, maxWpm, latencySec, acqMinSec, acqMaxSec, newGapSec;
   float32_t langWeight, squelch_dB, minInBand_dB, adaptRate, minCharSp;
   uint16_t  acqMarks;
   bool      prosignChars;

   void initDemod(float32_t fs);
   void buildTree(void);
   void designFIR(void);
   void resetService(void);
   void detInit(cwdDet* d, float32_t df, int lc, uint32_t startTick);
   void detLevels(cwdDet* d, uint32_t t0, uint32_t t1);
   int  detTick(cwdDet* d, cwdElem* out);
   void detSetLong(cwdDet* d);
   void snrElem(const cwdElem& e);
   float32_t snrNow(void);
   void spectrum(uint32_t endTick, float32_t* pw);
   float32_t findPeak(const float32_t* pw, float32_t* snr_dB);
   void fft256(void);
   void elemIn(const cwdElem& e);
   void glitchFlush(void);
   void viterbiReset(void);
   void viterbiStep(const cwdElem& e);
   void commit(bool all);
   float32_t ll(int cls, float32_t x);
   void modelUpdate(int cls, float32_t x);
   void modelDefault(cwdModel* m, float32_t dotSec);
   void modelOrder(cwdModel* m);
   float32_t dotFromElems(const cwdElem* el, int n, float32_t guess);
   void fitModel(const cwdElem* el, int n, const cwdModel* prior, float32_t n0, cwdModel* out);
   float32_t scoreModel(const cwdElem* el, int n, const cwdModel* m);
   int  cleanElems(const cwdElem* in, int n, cwdElem* out, float32_t gmin);
   static bool isGlitch(const cwdElem& e, float32_t gMark, float32_t gSpace);
   int  runDet(cwdDet* d, uint32_t t0, uint32_t t1, cwdElem* el, int maxEl);
   bool acquire(bool fast);
   void overEnded(void);
   int  matchProfile(float32_t df);
   void saveProfile(void);
   void putChars(const char* s);
   void emitToken(int tok);
   int  lcFor(float32_t dotSec);
   float32_t dotSec(void) { return expf(model.s); }
   float32_t clampS(float32_t s);
   uint32_t ticksBack(uint32_t n)  { return (procTick > n) ? procTick - n : 0; }
};
#endif
