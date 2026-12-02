/*
 * radioQ65Decoder.h
 *
 * Q65 decoder for the OpenAudio_ArduinoLibrary.  This is the non-real-time
 * half of Q65 reception.  RadioQ65Demodulator_F32 (an audio class)
 * decimates the audio to 6 kHz into a ring buffer.  This class, called
 * from loop(), turns those samples into symbol spectra, finds Q65 signals
 * and decodes them.  It is not an audio class and does not appear in the
 * Design Tool.
 *
 * Copyright (c) 2026
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program.  If not, see <https://www.gnu.org/licenses/>.
 *
 * Portions (77-bit message packing and unpacking) are from Karlis Goba's
 * ft8_lib, https://github.com/kgoba/ft8_lib, MIT License, Copyright (c)
 * 2018 Karlis Goba, as used in radioFT8Modulator_F32 and the FT8Receive
 * example.
 *
 * *** CREDITS / REFERENCE ***
 * Q65 was designed by Joe Taylor K1JT and Nico Palermo IV3NWV.  The
 * protocol is defined by the WSJT-X source, https://github.com/wsjtx/wsjtx
 * (GPL v3), lib/qra/q65.  This class is a new implementation for the
 * Teensy, written from the protocol and the published descriptions:
 *   "Quick-Start Guide to Q65", K1JT, G4WJS, K9AN and IV3NWV, 2021.
 * The code tables (generator matrix, sync pattern, CRC-12) are the ones
 * used by RadioQ65Modulator_F32.  The decoder's Tanner graph is derived
 * from that generator matrix: the (65,15) code is a repeat-accumulate
 * code, and row j of the generator differs from row j-1 in exactly one
 * place, so parity symbol p[j] = p[j-1] + w[j]*m[i[j]] over GF(64).
 *
 * *** HOW IT WORKS ***
 * 1 - Spectra.  Every half symbol (or quarter, see setTimeStepsPerSymbol())
 *     an FFT of one symbol length, zero padded by 2, is computed from the
 *     ring buffer.  The bins are 1/2 of the A-mode tone spacing.  Power in
 *     the search band is stored as uint8_t, 0.5 dB per step.  The FFT is
 *     a mixed radix (2, 3, 4, 5) FFT, as the Q65 symbol lengths at 6 kHz
 *     (900, 1800, 3600, 8000 and 20736 samples) are not powers of 2.
 * 2 - Sync.  For every start time in the DT range and every frequency in
 *     the search band, power at the 22 sync positions of tone 0 is summed.
 *     This is done for several frequency widths, to find signals spread by
 *     Doppler.  The best few are candidates.
 * 3 - Metrics.  For each candidate, the power at each of the 64 data
 *     tones, for each of the 63 data symbols, becomes a probability.  With
 *     no spread this uses the AWGN (Bessel function) metric.  With spread it
 *     uses a Rayleigh fading metric that weights the bins around each tone.
 *     Several spread widths are tried.
 * 4 - Decoding.  Belief propagation over GF(64), using Walsh-Hadamard
 *     transforms at the check nodes, then a CRC-12 check.
 * 5 - A priori (AP) decoding.  With MyCall and DxCall set, the known
 *     message bits are fixed before decoding.  The types follow WSJT-X:
 *     q1 = CQ, q2 = MyCall, q3 = MyCall + DxCall.
 * 6 - List decoding.  With MyCall and DxCall set, all the messages likely
 *     in a QSO are encoded (about 110 of them) and compared directly with
 *     the received spectra.  Reported as type q4 (WSJT-X list decoding).
 * 7 - Averaging.  Spectra near the Rx frequency are averaged over
 *     successive periods of the same parity (odd/even).  If a single
 *     period fails to decode, the average is tried.
 *
 * *** TIMING ***
 * The sketch calls startPeriod() at the start of each T/R period, at the
 * same moment that a transmitter would start its period.  The nominal
 * signal start is 0.5 s later for 15 and 30 s periods and 1.0 s later
 * for 60, 120 and 300 s periods (as WSJT-X and RadioQ65Modulator_F32).
 * DT is measured from that nominal start.  setDtRange() sets how far
 * early or late a signal may be: the default is -1.0 to +1.0 s.  EME needs
 * about -0.5 to +3.0 s; aircraft scatter may need a wider range.
 * Decoding is ready when the latest possible signal could have ended, so
 * a large dtMax delays decoding.
 * The sketch calls service() every pass through loop().  When it returns
 * Q65_READY, decode() can be called.
 *
 * *** PERFORMANCE ***
 * Measured by simulation (signals from RadioQ65Modulator_F32, white
 * Gaussian noise, random frequency and DT), 30 s period, submode A.  SNR
 * is in 2500 Hz; "50%" is the SNR decoded half the time.
 *   No AP:                    50% at about -24.0 dB (WSJT-X: -24.8 dB)
 *   With signal exactly on the time/frequency grid: about -24.9 dB, so the
 *   decoder itself matches WSJT-X.  The 0.8 dB difference is because
 *   spectra are stored only every half symbol (to save memory); with 4
 *   steps per symbol it is about 0.5 dB.
 *   AP q1-q3 (MyCall, DxCall): 50% at about -26.2 dB
 *   AP and list decoding:     50% at about -27.3 dB (WSJT-X max AP: -26.6)
 *   Averaging, no AP, -27 dB: most decode after 3 or 4 periods
 *   No false decodes in 1000 noise-only periods with 16
 *   candidates, AP, list decoding and averaging all on.
 * Doppler spread: the spread is measured and reported.  Sensitivity
 * drops with spread (about 4.5 dB at a spread of 1.5 tone spacings in
 * 60C); this has not yet been compared with WSJT-X.
 * Decode time: about 100 ms worst case per period on a 2.3 GHz PC with
 * default settings, so roughly 1 to 1.5 s on a Teensy 4.x (to be
 * measured).  Use setMaxCandidates() and setSpreadTries() to reduce it,
 * which matters most for 15 s periods.
 *
 * *** FREQUENCY RANGE ***
 * The 6 kHz sample rate gives a passband of 100 to 2800 Hz, and all 65
 * tones must fit in it.  The highest tone 0 frequency is 2800 Hz minus
 * 64 tone spacings: for example 2587 Hz for 30A, but only 1093 Hz for
 * 15C, 30D and 60E, which are 1733 Hz wide.
 *
 * *** MEMORY ***
 * Spectra memory is rows x columns bytes, where rows are about
 * 170 + 2*(dtMax-dtMin)/symbolTime and columns cover the search band at
 * half the A tone spacing.  If a Teensy 4.1 has PSRAM, the spectra and the
 * averaging buffers go there and full-band searches work in all modes.
 * Without PSRAM, if the spectra do not fit, the search is limited to the
 * Rx frequency +/- tolerance and, if needed, the frequency resolution is
 * reduced for submodes C, D and E.  getConfigInfo() and printInfo() show
 * what was set up.  120 and 300 s periods always work with an Rx window.
 */

#ifndef _radioQ65decoder_h
#define _radioQ65decoder_h

#include "Arduino.h"
#include "arm_math.h"
#include <math.h>

// Ring buffer of 6 kHz samples, filled by RadioQ65Demodulator_F32
struct Q65SampleRing {
   int16_t*  buf;
   uint32_t  size;               // Power of 2
   uint32_t  mask;               // size - 1
   volatile uint32_t count;      // Total samples written
   float32_t scale;              // int16_t units per 1.0
   };

// One decoded message
struct q65Result {
   char      msg[38];       // Message text, as WSJT-X shows it
   float32_t snr2500;       // dB in 2500 Hz.  Approximate.
   float32_t dt;            // Seconds from the nominal start
   float32_t freq;          // Hz, frequency of tone 0 (sync tone)
   float32_t dopplerSpread; // Hz, estimated Doppler spread (0 if none)
   float32_t quality;       // Decode quality (z score); larger is better
   uint8_t   apType;        // 0 none, 1 CQ, 2 MyCall, 3 MyCall+DxCall,
                            // 4 list decode.  WSJT-X shows "q<apType>"
   uint8_t   nAvg;          // 1 = single period, >1 = periods averaged
   bool      listDecode;    // Decoded by list decoding (also apType 4)
   };

// service() return values
#define Q65_IDLE        0   // No period started
#define Q65_COLLECTING  1   // Computing spectra for the current period
#define Q65_READY       2   // Spectra complete; call decode()
#define Q65_ERROR       3   // Memory or setup problem, see printInfo()

#define Q65_MAX_CAND      16
#define Q65_LIST_MAX      120
#define Q65_AVG_MAX       10    // Periods averaged before older ones fade

class RadioQ65Decoder {
public:
   RadioQ65Decoder(Q65SampleRing *_ring);
   ~RadioQ65Decoder();

   // ----------------  Mode  ----------------
   // T/R period 15, 30, 60, 120 or 300 s and submode 0-4 or 'A'-'E'.
   // Returns false and makes no change if not valid.  Takes effect at the
   // next startPeriod().
   bool setMode(uint16_t _periodSec, int _submode);
   bool setMode(uint16_t _periodSec, char _submode);
   uint16_t getPeriod(void)    { return periodSec; }
   uint16_t getSubmode(void)   { return submode; }
   void getModeName(char* _s); // e.g. "Q65-30A", needs 9 characters

   // ----------------  Search  ----------------
   // Range for the tone 0 (sync tone) frequency, Hz.  The whole signal
   // must be within 100 to 2800 Hz.  Default 200 to 2500 Hz, reduced so
   // that the top tone is below 2800 Hz.
   void setSearchBand(float32_t _fLow, float32_t _fHigh);

   // Rx frequency (tone 0) and tolerance, Hz.  Candidates in this window
   // are decoded first, and AP decoding, list decoding and averaging use
   // this window only.  _fRx = 0 for none.  Default 1000 +/- 100 Hz.
   void setRxFrequency(float32_t _fRx, float32_t _fTol);

   // Search only the Rx window, like WSJT-X "single decode".  Uses much
   // less memory.  Default false.
   void setRxWindowOnly(bool _rxOnly);

   // DT range, seconds from the nominal start.  Default -1.0, +1.0.
   void setDtRange(float32_t _dtMin, float32_t _dtMax);

   // Spectra per symbol, 2 or 4, or 0 for automatic (default): 4 if
   // PSRAM is present, otherwise 2.  4 gains about 0.3 dB, for twice the
   // spectra memory.
   void setTimeStepsPerSymbol(uint8_t _n);

   // Width of a stored frequency bin, in units of half the A tone spacing:
   // 1, 2 or 4, or 0 for automatic (default).  Automatic uses 1 if it
   // fits in memory.  Larger values save memory but lose sensitivity for
   // signals without Doppler spread.  Not more than the tone spacing.
   void setFreqBinWidth(uint8_t _halfBins);

   // Maximum number of sync candidates decoded per period.  Default 8.
   void setMaxCandidates(uint8_t _n);

   // Maximum belief propagation iterations.  Default 50.
   void setMaxIterations(uint8_t _n);

   // Number of Doppler spread widths tried per candidate, 1 to 7.
   // Default 4.  1 tries only the width that the sync search found.
   void setSpreadTries(uint8_t _n)  { maxHyp = (_n < 1) ? 1 : ((_n > 7) ? 7 : _n); }

   // Maximum Doppler spread tried, Hz.  0 for automatic (default), which
   // tries spreads up to about 4 tone spacings.
   void setMaxSpread_Hz(float32_t _spread);

   // ----------------  A priori, list decoding, averaging  ----------------
   // Callsigns, upper case.  "" to clear.  Grid is 4 characters.
   void setMyCall(const char* _call);
   void setDxCall(const char* _call);
   void setDxGrid(const char* _grid);

   // Maximum AP type: 0 off, 1 CQ, 2 MyCall, 3 MyCall+DxCall.  Default 3.
   void setMaxAP(uint8_t _ap);

   // List decoding (needs MyCall and DxCall).  Default on.
   void enableListDecoding(bool _on)   { listOn = _on; }

   // Averaging of periods with the same parity.  Default off.
   void enableAveraging(bool _on)      { avgOn = _on; if(!_on) clearAverage(); }
   // Clear the average after a successful decode.  Default true.
   void setAutoClearAverage(bool _on)  { avgAutoClear = _on; }
   void clearAverage(void);
   uint8_t getAverageCount(uint8_t _parity) { return _parity ? nAvg[1] : nAvg[0]; }

   // ----------------  Operation  ----------------
   // Call at the start of each T/R period.  _parity is 0 for even and 1
   // for odd periods; it selects the averaging buffer.  Returns false if
   // a decode for the previous period has not been done yet (that period
   // is then abandoned) or memory could not be allocated.
   bool startPeriod(uint8_t _parity = 0);

   // Stop collecting; no decode.
   void cancelPeriod(void)  { state = Q65_IDLE; }

   // Call every pass of loop().  Computes any spectra that are ready.
   // Returns Q65_IDLE, Q65_COLLECTING, Q65_READY or Q65_ERROR.
   int service(void);

   // Decode the completed period.  Returns the number of results put in
   // _results (at most _maxResults).  Returns -1 if not Q65_READY.
   // State returns to Q65_IDLE.
   int decode(q65Result* _results, int _maxResults);

   // ----------------  Information  ----------------
   bool psramPresent(void)            { return psramMB > 0; }
   uint32_t getSpectraBytes(void)     { return spectraBytes; }
   float32_t getFreqResolution_Hz(void) { return binHz; }
   bool getRxWindowOnlyInUse(void)    { return rxOnlyInUse; }
   uint32_t getLastDecodeTime_ms(void) { return lastDecodeMs; }
   uint32_t getOverrunCount(void)     { return overruns; }
   float32_t getBaud(void)            { return 6000.0f/(float32_t)nsps; }
   float32_t getToneSpacing_Hz(void)  { return (float32_t)(1<<submode)*getBaud(); }
   float32_t getSymbolTime_s(void)    { return (float32_t)nsps/6000.0f; }
   float32_t getNominalStart_s(void)  { return (periodSec <= 30) ? 0.5f : 1.0f; }
   void printInfo(void);

private:
   Q65SampleRing *ring;

   // ---- Settings ----
   uint16_t  periodSec = 30;
   uint16_t  submode = 0;
   uint32_t  nsps = 1800;          // Samples per symbol at 6 kHz
   float32_t fLow = 200.0f, fHigh = 2500.0f;
   float32_t fRx = 1000.0f, fTol = 100.0f;
   bool      rxOnly = false;
   float32_t dtMin = -1.0f, dtMax = 1.0f;
   uint8_t   nStep = 2;
   uint8_t   nStepReq = 0;         // 0 = automatic
   uint8_t   hReq = 0;             // Requested bin width, 0 = auto
   uint8_t   maxCand = 8;
   uint8_t   maxIter = 50;
   uint8_t   maxHyp = 4;           // Spread widths tried per candidate
   uint8_t   bpAbortIter = 12;     // BP early stop: at this iteration ...
   uint8_t   bpAbortUnsat = 15;    // ... stop if more checks than this fail
   float32_t maxSpreadHz = 0.0f;
   uint8_t   maxAP = 3;
   bool      listOn = true;
   bool      avgOn = false;
   bool      avgAutoClear = true;
   char      myCall[12] = "";
   char      dxCall[12] = "";
   char      dxGrid[6] = "";
   bool      configDirty = true;
   bool      listDirty = true;

   // ---- Derived configuration ----
   uint32_t  hop = 900;            // Samples between spectra
   uint32_t  M = 1800;             // Complex FFT size (= nsps)
   uint32_t  N = 3600;             // Real FFT size, zero padded (= 2*nsps)
   uint8_t   h = 1;                // Stored bin width, half-bins
   uint16_t  sp = 2;               // Tone spacing in stored bins
   float32_t binHz = 1.6667f;      // Stored bin width, Hz
   int32_t   col0 = 0;             // First stored bin, in units of h half-bins
   uint16_t  nCols = 0;
   uint16_t  nRows = 0;
   uint16_t  nR0 = 0;              // Number of start rows searched
   int32_t   c0Lo = 0, c0Hi = 0;   // Tone 0 search range, stored bins (absolute)
   bool      rxOnlyInUse = false;
   int32_t   rowStartOffset = 0;   // Samples from period start to row 0
   uint32_t  spectraBytes = 0;
   uint8_t   jMax = 0;             // Largest spread half-width tried, bins

   // ---- Memory ----
   uint8_t   psramMB = 0;
   uint8_t*  spec = NULL;          // [nRows][nCols]
   uint32_t  specAlloc = 0;
   bool      specInPsram = false;
   float32_t* invBase = NULL;      // [nCols]
   float32_t* fftOut = NULL;       // [2*M] complex
   float32_t* cosTab = NULL;       // [N/4+1]
   uint32_t  fftAllocM = 0;
   int       fftFactors[2*16];
   float32_t lin[256];             // uint8_t log power to linear

   // ---- Period state ----
   int       state = Q65_IDLE;
   uint8_t   parity = 0;
   uint32_t  periodStart = 0;      // Ring count at startPeriod()
   uint16_t  rowsDone = 0;
   uint32_t  overruns = 0;
   uint32_t  lastDecodeMs = 0;

   // ---- Averaging ----
   float32_t* avg[2] = {NULL, NULL};   // [nRows][avgCols]
   uint8_t   nAvg[2] = {0, 0};
   int32_t   avgCol0 = 0;          // Absolute stored bin of avg column 0
   uint16_t  avgCols = 0;
   uint16_t  avgRows = 0;
   uint32_t  avgKey = 0;           // Configuration the averages belong to
   bool      avgInPsram[2] = {false, false};
   float32_t* viewAvg = NULL;      // Non-NULL: L() reads the average
   float32_t viewAvgScale = 1.0f;
   float32_t viewN = 1.0f;         // Periods in the data being decoded
   float32_t viewVar = 1.0f;       // Noise variance per bin, 1/viewN

   // ---- Decoder working storage ----
   float32_t intr[65][64];         // Intrinsic probabilities per variable
   float32_t c2v[149][64];         // Check-to-variable messages
   uint8_t   hardDec[65];

   // ---- List decoding ----
   uint8_t   listCw[Q65_LIST_MAX][63];
   char      listMsg[Q65_LIST_MAX][24];
   uint8_t   nList = 0;

   // ---- AP ----
   uint8_t   apMask[4][13];        // Known bits per message symbol, type 1-3
   uint8_t   apVal[4][13];
   bool      apValid[4] = {false, false, false, false};

   struct cand {
      int16_t  r0;        // Start row
      int32_t  c0;        // Tone 0 stored bin, absolute
      uint8_t  j;         // Sync window half-width, bins
      float32_t z;        // Sync score
      bool     inRx;
      };
   cand cands[Q65_MAX_CAND];
   int nCands = 0;

   // ---- Internal functions ----
   void configure(void);
   bool allocate(void);
   void freeSpectra(void);
   void computeRow(uint16_t r);
   void computeBase(void);
   inline float32_t L(int r, int32_t c) {   // Normalized power, noise = 1
      if(viewAvg)
         {
         int32_t k = c - avgCol0;
         if(k < 0 || k >= (int32_t)avgCols) return 1.0f;
         return viewAvg[(uint32_t)r*avgCols + k]*viewAvgScale;
         }
      int32_t k = c - col0;
      if(k < 0 || k >= (int32_t)nCols) return 1.0f;
      return lin[spec[(uint32_t)r*nCols + k]]*invBase[k];
      }
   int  findCandidates(int32_t cLo, int32_t cHi, bool rxPriority);
   int  decodeCandidate(const cand* cd, q65Result* res, bool apAllowed, uint8_t nAveraged);
   void computeIntrinsics(const cand* cd, int jw, float32_t gamma);
   float32_t estimateGamma(const cand* cd, int jw);
   bool bpDecode(uint8_t apType, uint8_t* msg15);
   float32_t codewordZ(const cand* cd, int jw, const uint8_t* cw63, bool withSync);
   float32_t leakage(int jw);
   float32_t cwEnergy(const cand* cd, int jw, const uint8_t* cw63, int dr, int dc);
   void fillResult(const cand* cd, int jw, const uint8_t* cw63, const uint8_t* msg13,
                   uint8_t apType, uint8_t nAveraged, float32_t z, q65Result* res);
   bool alreadyHave(q65Result* res, int n, const char* msg);
   void buildAP(void);
   void buildList(void);
   void accumulateAverage(void);

   // FFT
   bool fftSetup(uint32_t _M);
   void fftWork(float32_t* fout, uint32_t fIdx, uint32_t fstride, const int* factors);
   void fftButterfly(float32_t* fout, uint32_t fstride, int p, int m);
   inline float32_t cosN(uint32_t i);
   inline float32_t sinN(uint32_t i);
   inline void fftInput(uint32_t idx, float32_t* re, float32_t* im);
   uint32_t fftRowStart = 0;       // Ring sample index of current FFT input

   // Q65 code
   static uint8_t gfMul(uint8_t a, uint8_t b);
   static void crc12(const uint8_t* x, int sz, uint8_t* y);
   static void encode(const uint8_t* msg13, uint8_t* cw63);
   static void wht64(float32_t* v);

   // Message packing and unpacking (ft8_lib)
   int32_t pack28(const char* callsign);
   uint16_t packgrid(const char* grid4);
   int  pack77_1(const char* msg, uint8_t* b77);
   static void payloadToSymbols(const uint8_t* b77, uint8_t* sym13);
   static void symbolsToPayload(const uint8_t* sym13, uint8_t* b77);
   int  unpack77(const uint8_t* a77, char* message);
   int  unpack28(uint32_t n28, uint8_t ip, uint8_t i3, char* result);
   int  unpackType1(const uint8_t* a77, uint8_t i3, char* f1, char* f2, char* f3);
   int  unpackText(const uint8_t* a71, char* text);
   int  unpackNonstandard(const uint8_t* a77, char* f1, char* f2, char* f3);
   static char charn(int c, int table_idx);
   static void int_to_dd(char* str, int value, int width, bool full_sign);
   static int  dd_to_int(const char* str, int length);
   static char* trim(char* str);
   static bool starts_with(const char* s, const char* prefix);
   static bool is_digit(char c);
   static bool is_letter(char c);
   static int  char_index(const char* s, char c);
};
#endif
