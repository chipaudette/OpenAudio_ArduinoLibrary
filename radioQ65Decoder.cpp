/*
 * radioQ65Decoder.cpp
 *
 * Q65 decoder.  See radioQ65Decoder.h for the description and license
 * (GNU GPL v3).
 * 
 * Credits - This Q65 decoder exists because of the huge contribution
 * of the WSJT-X including the principal creators, Joe Taylor, K1JT;
 * Bill Somerville, G4WJS; Steve Franke, K9AN; and Nico Palermo, IV3NWV
 * and all those that have contributed to the project.  This class
 * is not original in concept or implementation as it sits upon the
 * 2026 version of the Open WSJT-X source code.  This implementation
 * was directed and specified by W7PUA but the details were crafted, for
 * the most part by Anthropic's Claude program.  W7PUA is the test person
 * for the program and takes responsibility for implementation errors! 
 * But, that in turn is limited by the above license!!
 *
 * Copyright (c) 2026 Bob Larkin
 */

#include "radioQ65Decoder.h"
#include <string.h>
#include <stdlib.h>

#if defined(ARDUINO_TEENSY41)
extern "C" uint8_t external_psram_size;    // MB, set by Teensy startup code
#endif

// ---------------------------------------------------------------------------
// Q65 protocol constants (same as RadioQ65Modulator_F32)
// ---------------------------------------------------------------------------

// Sync symbol positions, 0-based
static const uint8_t kSync[22] = {
   0, 8,11,12,14,21,22,25,26,32,34,37,45,49,54,59,61,65,68,73,75,84 };

// GF(64) arithmetic, primitive polynomial x^6 + x + 1
static const uint8_t kLog[64] = {
    0,  0,  1,  6,  2, 12,  7, 26,  3, 32, 13, 35,  8, 48, 27, 18,
    4, 24, 33, 16, 14, 52, 36, 54,  9, 45, 49, 38, 28, 41, 19, 56,
    5, 62, 25, 11, 34, 31, 17, 47, 15, 23, 53, 51, 37, 44, 55, 40,
   10, 61, 46, 30, 50, 22, 39, 43, 29, 60, 42, 21, 20, 59, 57, 58 };
static const uint8_t kExp[63] = {
    1,  2,  4,  8, 16, 32,  3,  6, 12, 24, 48, 35,  5, 10, 20, 40,
   19, 38, 15, 30, 60, 59, 53, 41, 17, 34,  7, 14, 28, 56, 51, 37,
    9, 18, 36, 11, 22, 44, 27, 54, 47, 29, 58, 55, 45, 25, 50, 39,
   13, 26, 52, 43, 21, 42, 23, 46, 31, 62, 63, 61, 57, 49, 33 };

// The (65,15) QRA code as a repeat-accumulate code.  These are the
// differences between successive rows of the generator matrix kQ65Gen[][]
// in radioQ65Modulator_F32.cpp:  p[j] = p[j-1] + kAccW[j]*m[kAccI[j]],
// with p[-1] = 0.  m[0..12] are the message symbols and m[13], m[14] the
// CRC-12 symbols (punctured, not transmitted).
static const uint8_t kAccI[50] = {
   13, 1, 3, 4, 8,12, 9,14,10, 5, 0, 7, 1,11, 8, 9,12, 6, 3,10,
    7, 5, 2,13,12, 4, 8, 0, 1,11, 2, 9,14, 5, 6,13, 7,12,11, 2,
    9, 0,10, 4, 7,14, 8,11, 3, 6 };
static const uint8_t kAccW[50] = {
    1,20, 1, 1,10,44, 1,14,31,33,56, 1,21,36,33,16, 8,53,34, 1,
   53, 1,60,48, 1,55,42,57, 1, 1, 1,33, 1,32, 1,49,22,37,49,61,
   48, 1,56,54,34,15, 1,20,35,52 };

#define Q65_CRC12_POLY 0xF01

// Tanner graph, built once.  Variables 0-14 are m[], 15-64 are p[].
// Check j: p[j] + p[j-1] + w*m[i] = 0.
static uint8_t  gChkDeg[50];
static uint8_t  gChkVar[50][3];
static uint8_t  gChkW[50][3];
static uint8_t  gChkEdge[50][3];
static uint8_t  gVarDeg[65];
static uint8_t  gVarEdge[65][8];
static uint8_t  gMul[64][64];      // GF(64) multiply table
static uint8_t  gDataPos[63];      // Channel symbol position of data symbol i
static bool     gTablesBuilt = false;

static void buildTables(void) {
   if(gTablesBuilt) return;
   for(int a=0; a<64; a++)
      for(int b=0; b<64; b++)
         gMul[a][b] = (a == 0 || b == 0) ? 0 : kExp[(kLog[a] + kLog[b]) % 63];
   for(int v=0; v<65; v++)
      gVarDeg[v] = 0;
   int e = 0;
   for(int j=0; j<50; j++)
      {
      int d = 0;
      gChkVar[j][d] = 15 + j;   gChkW[j][d] = 1;   d++;
      if(j > 0)
         { gChkVar[j][d] = 15 + j - 1;  gChkW[j][d] = 1;  d++; }
      gChkVar[j][d] = kAccI[j];  gChkW[j][d] = kAccW[j];  d++;
      gChkDeg[j] = d;
      for(int s=0; s<d; s++)
         {
         int v = gChkVar[j][s];
         gChkEdge[j][s] = e;
         gVarEdge[v][gVarDeg[v]++] = e;
         e++;
         }
      }
   // e is now 149
   int k = 0, js = 0;
   for(int i=0; i<85; i++)
      {
      if(js < 22 && i == kSync[js])  js++;
      else                           gDataPos[k++] = i;
      }
   gTablesBuilt = true;
   }

// Natural log of the modified Bessel function I0(x), x >= 0
static float32_t logI0(float32_t x) {
   if(x < 3.75f)
      {
      float32_t t = x/3.75f;
      t *= t;
      return logf(1.0f + t*(3.5156229f + t*(3.0899424f + t*(1.2067492f +
                  t*(0.2659732f + t*(0.0360768f + t*0.0045813f))))));
      }
   float32_t t = 3.75f/x;
   return x - 0.5f*logf(x) + logf(0.39894228f + t*(0.01328592f +
          t*(0.00225319f + t*(-0.00157565f + t*(0.00916281f +
          t*(-0.02057706f + t*(0.02635537f + t*(-0.01647633f +
          t*0.00392377f))))))));
   }

// ---------------------------------------------------------------------------
// Construction and settings
// ---------------------------------------------------------------------------

RadioQ65Decoder::RadioQ65Decoder(Q65SampleRing *_ring) {
   ring = _ring;
   buildTables();
   for(int v=1; v<256; v++)
      lin[v] = powf(10.0f, 0.05f*(float32_t)(v - 240));
   lin[0] = 0.0f;
#if defined(ARDUINO_TEENSY41)
   psramMB = external_psram_size;
#else
   psramMB = 0;
#endif
   }

RadioQ65Decoder::~RadioQ65Decoder() {
   freeSpectra();
   clearAverage();
   for(int p=0; p<2; p++)
      {
      if(avg[p])
         {
#if defined(ARDUINO_TEENSY41)
         if(avgInPsram[p]) extmem_free(avg[p]); else
#endif
         free(avg[p]);
         avg[p] = NULL;
         }
      }
   }

bool RadioQ65Decoder::setMode(uint16_t _periodSec, int _submode) {
   uint32_t n;
   switch(_periodSec)
      {
      case 15:   n = 900;    break;
      case 30:   n = 1800;   break;
      case 60:   n = 3600;   break;
      case 120:  n = 8000;   break;
      case 300:  n = 20736;  break;
      default:   return false;
      }
   if(_submode < 0 || _submode > 4)
      return false;
   periodSec = _periodSec;
   submode = _submode;
   nsps = n;
   configDirty = true;
   return true;
   }

bool RadioQ65Decoder::setMode(uint16_t _periodSec, char _submode) {
   if(_submode >= 'a' && _submode <= 'e') _submode -= ('a' - 'A');
   if(_submode < 'A' || _submode > 'E') return false;
   return setMode(_periodSec, (int)(_submode - 'A'));
   }

void RadioQ65Decoder::getModeName(char* _s) {
   sprintf(_s, "Q65-%d%c", (int)periodSec, (char)('A' + submode));
   }

void RadioQ65Decoder::setSearchBand(float32_t _fLow, float32_t _fHigh) {
   if(_fHigh < _fLow) { float32_t t = _fLow; _fLow = _fHigh; _fHigh = t; }
   fLow = _fLow;  fHigh = _fHigh;
   configDirty = true;
   }

void RadioQ65Decoder::setRxFrequency(float32_t _fRx, float32_t _fTol) {
   if(_fTol < 1.0f) _fTol = 1.0f;
   if(_fRx != fRx || _fTol != fTol)
      {
      fRx = _fRx;  fTol = _fTol;
      // Full band spectra do not depend on the Rx frequency
      if(rxOnly || rxOnlyInUse || spec == NULL)
         configDirty = true;
      }
   }

void RadioQ65Decoder::setRxWindowOnly(bool _rxOnly) {
   rxOnly = _rxOnly;
   configDirty = true;
   }

void RadioQ65Decoder::setDtRange(float32_t _dtMin, float32_t _dtMax) {
   if(_dtMax < _dtMin) { float32_t t = _dtMin; _dtMin = _dtMax; _dtMax = t; }
   dtMin = _dtMin;  dtMax = _dtMax;
   configDirty = true;
   }

void RadioQ65Decoder::setTimeStepsPerSymbol(uint8_t _n) {
   nStepReq = (_n == 0) ? 0 : ((_n >= 4) ? 4 : 2);
   configDirty = true;
   }

void RadioQ65Decoder::setFreqBinWidth(uint8_t _halfBins) {
   if(_halfBins != 0 && _halfBins != 1 && _halfBins != 2 && _halfBins != 4)
      return;
   hReq = _halfBins;
   configDirty = true;
   }

void RadioQ65Decoder::setMaxCandidates(uint8_t _n) {
   if(_n < 1) _n = 1;
   if(_n > Q65_MAX_CAND) _n = Q65_MAX_CAND;
   maxCand = _n;
   }

void RadioQ65Decoder::setMaxIterations(uint8_t _n) {
   if(_n < 5) _n = 5;
   maxIter = _n;
   }

void RadioQ65Decoder::setMaxSpread_Hz(float32_t _spread) {
   maxSpreadHz = (_spread < 0.0f) ? 0.0f : _spread;
   configDirty = true;
   }

void RadioQ65Decoder::setMyCall(const char* _call) {
   strncpy(myCall, _call, 11);  myCall[11] = 0;
   listDirty = true;
   }

void RadioQ65Decoder::setDxCall(const char* _call) {
   strncpy(dxCall, _call, 11);  dxCall[11] = 0;
   listDirty = true;
   }

void RadioQ65Decoder::setDxGrid(const char* _grid) {
   strncpy(dxGrid, _grid, 5);  dxGrid[5] = 0;
   listDirty = true;
   }

void RadioQ65Decoder::setMaxAP(uint8_t _ap) {
   maxAP = (_ap > 3) ? 3 : _ap;
   }

void RadioQ65Decoder::clearAverage(void) {
   nAvg[0] = 0;
   nAvg[1] = 0;
   }

// ---------------------------------------------------------------------------
// Configuration and memory
// ---------------------------------------------------------------------------

void RadioQ65Decoder::configure(void) {
   if(nStepReq == 0)
      nStep = (psramMB > 0) ? 4 : 2;
   else
      nStep = nStepReq;
   M = nsps;
   N = 2*nsps;
   hop = nsps/nStep;
   float32_t nominal = getNominalStart_s();
   rowStartOffset = (int32_t)lrintf((nominal + dtMin)*6000.0f);
   nR0 = (uint16_t)((dtMax - dtMin)*6000.0f/(float32_t)hop) + 1;
   nRows = nR0 + nStep*84 + 1;     // +1 for DT interpolation
   }

void RadioQ65Decoder::freeSpectra(void) {
   if(spec)
      {
#if defined(ARDUINO_TEENSY41)
      if(specInPsram) extmem_free(spec); else
#endif
      free(spec);
      spec = NULL;
      }
   if(invBase) { free(invBase);  invBase = NULL; }
   specAlloc = 0;
   spectraBytes = 0;
   }

// Sets up the spectra layout and allocates memory.  Tries full band with
// the finest frequency resolution first, then the Rx window, then coarser
// resolution (submodes B-E only).
bool RadioQ65Decoder::allocate(void) {
   configure();
   if(!fftSetup(M))
      return false;
   freeSpectra();

   float32_t halfHz = 0.5f*getBaud();
   uint16_t spHalf = 2 << submode;         // Tone spacing in half-bins
   float32_t topHz = 64.0f*getToneSpacing_Hz();
   uint8_t hList[3];
   int nh = 0;
   if(hReq)
      hList[nh++] = (hReq <= spHalf) ? hReq : spHalf;
   else
      {
      hList[nh++] = 1;
      if(spHalf >= 4) hList[nh++] = 2;
      if(spHalf >= 8) hList[nh++] = 4;
      }

   for(int pass=0; pass<2; pass++)    // pass 0 full band, 1 Rx window
      {
      bool useRx = rxOnly || pass == 1;
      if(pass == 1 && rxOnly) break;  // Already tried
      if(pass == 1 && fRx <= 0.0f) break;
      float32_t fa, fb;
      if(useRx) { fa = fRx - fTol;  fb = fRx + fTol; }
      else      { fa = fLow;        fb = fHigh; }
      if(fa < 100.0f) fa = 100.0f;
      if(fb > 2800.0f - topHz) fb = 2800.0f - topHz;
      if(fb < fa)
         continue;
      for(int ih=0; ih<nh; ih++)
         {
         uint8_t hh = hList[ih];
         // Full band without PSRAM: only the finest resolution, then go
         // to the Rx window before giving up resolution.
         if(pass == 0 && !rxOnly && ih > 0 && fRx > 0.0f)
            break;
         float32_t bHz = hh*halfHz;
         uint16_t spp = spHalf/hh;
         uint8_t jm;
         if(maxSpreadHz > 0.0f)
            jm = (uint8_t)(0.5f*maxSpreadHz/bHz + 0.5f);
         else
            jm = 2*spp;
         if(jm > 32) jm = 32;
         int32_t cLo = (int32_t)(fa/bHz);
         int32_t cHi = (int32_t)(fb/bHz + 0.999f);
         int32_t first = cLo - jm - 2;
         if(first < 1) first = 1;
         int32_t last = cHi + 64*spp + jm + 2;
         int32_t maxCol = (int32_t)(M/hh) - 1;   // Below 3000 Hz
         if(last > maxCol) last = maxCol;
         uint32_t cols = last - first + 1;
         uint32_t bytes = (uint32_t)nRows*cols;

         uint8_t* p = NULL;
         bool inPsram = false;
#if defined(ARDUINO_TEENSY41)
         if(psramMB > 0)
            {
            p = (uint8_t*)extmem_malloc(bytes);
            inPsram = (p != NULL);
            }
#endif
         if(p == NULL)
            p = (uint8_t*)malloc(bytes);
         if(p == NULL)
            continue;
         float32_t* ib = (float32_t*)malloc(2*(cols + 2)*sizeof(float32_t));
         // Probe for 24 kB headroom for averaging and the rest of the sketch
         void* probe = malloc(24576);
         if(ib == NULL || probe == NULL)
            {
            if(probe) free(probe);
            if(ib) free(ib);
#if defined(ARDUINO_TEENSY41)
            if(inPsram) extmem_free(p); else
#endif
            free(p);
            continue;
            }
         free(probe);
         spec = p;
         specInPsram = inPsram;
         invBase = ib;
         specAlloc = bytes;
         spectraBytes = bytes;
         h = hh;
         sp = spp;
         binHz = bHz;
         jMax = jm;
         col0 = first;
         nCols = cols;
         c0Lo = cLo;
         c0Hi = cHi;
         rxOnlyInUse = useRx;
         configDirty = false;
         return true;
         }
      }
   return false;
   }

// ---------------------------------------------------------------------------
// Period control
// ---------------------------------------------------------------------------

bool RadioQ65Decoder::startPeriod(uint8_t _parity) {
   bool ok = true;
   if(ring == NULL || ring->buf == NULL)
      {
      state = Q65_ERROR;
      return false;
      }
   if(state == Q65_COLLECTING || state == Q65_READY)
      ok = false;               // Previous period abandoned
   if(configDirty)
      {
      if(!allocate())
         {
         state = Q65_ERROR;
         return false;
         }
      }
   parity = _parity ? 1 : 0;
   periodStart = ring->count;
   rowsDone = 0;
   state = Q65_COLLECTING;
   return ok;
   }

int RadioQ65Decoder::service(void) {
   if(state != Q65_COLLECTING)
      return state;
   uint32_t cnt = ring->count;
   int nDone = 0;
   while(rowsDone < nRows && nDone < 16)
      {
      uint32_t s0 = periodStart + (uint32_t)rowStartOffset + (uint32_t)rowsDone*hop;
      if((int32_t)(cnt - (s0 + nsps)) < 0)
         break;                       // Not all samples are here yet
      if(cnt - s0 > ring->size)       // Samples overwritten, decode too slow
         {
         memset(&spec[(uint32_t)rowsDone*nCols], 0, nCols);
         overruns++;
         }
      else
         computeRow(rowsDone);
      rowsDone++;
      nDone++;
      }
   if(rowsDone >= nRows)
      {
      computeBase();
      state = Q65_READY;
      }
   return state;
   }

// One row of spectra: FFT of nsps samples, zero padded to 2*nsps.
void RadioQ65Decoder::computeRow(uint16_t r) {
   fftRowStart = periodStart + (uint32_t)rowStartOffset + (uint32_t)r*hop;
   fftWork(fftOut, 0, 1, fftFactors);
   float32_t norm = 2.0f/(float32_t)nsps;
   norm *= norm;
   uint8_t* row = &spec[(uint32_t)r*nCols];
   uint32_t kb = (uint32_t)col0*h;    // First half-bin
   for(uint16_t c=0; c<nCols; c++)
      {
      float32_t pw = 0.0f;
      for(int u=0; u<h; u++, kb++)
         {
         // Real FFT from the complex FFT of even/odd samples
         uint32_t kr = (kb == 0) ? 0 : (M - kb);
         float32_t zr = fftOut[2*kb],  zi = fftOut[2*kb+1];
         float32_t cr = fftOut[2*kr],  ci = -fftOut[2*kr+1];   // conj(Z[M-k])
         float32_t er = 0.5f*(zr + cr), ei = 0.5f*(zi + ci);
         float32_t dr = zr - cr,        di = zi - ci;
         float32_t orr = 0.5f*di,       oi = -0.5f*dr;           // (Z-Zc)/(2j)
         float32_t wr = cosN(kb),       wi = -sinN(kb);
         float32_t xr = er + wr*orr - wi*oi;
         float32_t xi = ei + wr*oi + wi*orr;
         pw += xr*xr + xi*xi;
         }
      pw *= norm;
      int v = (pw > 1.0e-14f) ? (int)lrintf(20.0f*log10f(pw)) + 240 : 1;
      if(v < 1)   v = 1;
      if(v > 255) v = 255;
      row[c] = (uint8_t)v;
      }
   }

// Noise level for each column, robust to strong signals.  The median
// (from a histogram of the uint8_t values) gives a first estimate, as the
// median of exponential noise is 0.693 times its mean.  Then the mean of
// the values below 4 times that estimate is used, corrected for the
// truncation.  A column may have signal in a third of its rows (the sync
// tone of a strong signal) and still get a good noise estimate.
void RadioQ65Decoder::computeBase(void) {
   uint16_t hist[256];
   for(uint16_t c=0; c<nCols; c++)
      {
      memset(hist, 0, sizeof(hist));
      uint32_t n = 0;
      for(uint16_t r=0; r<nRows; r++)
         {
         uint8_t v = spec[(uint32_t)r*nCols + c];
         if(v) { hist[v]++;  n++; }
         }
      if(n == 0) { invBase[c] = 1.0f;  continue; }
      uint32_t half = n/2, acc = 0;
      int vm = 1;
      for(vm=1; vm<256; vm++)
         {
         acc += hist[vm];
         if(acc > half) break;
         }
      if(vm > 255) vm = 255;
      float32_t m1 = lin[vm]/0.6931f;
      float32_t s = 0.0f;
      uint32_t k = 0;
      for(int v=1; v<256; v++)
         if(hist[v] && lin[v] < 4.0f*m1)
            { s += hist[v]*lin[v];  k += hist[v]; }
      float32_t m2 = k ? (s/(float32_t)k)/0.925f : m1;
      invBase[c] = m2;             // Noise mean, for now
      }
   // A column with a signal in many rows (the sync tone) still reads a
   // little high.  The noise changes slowly with frequency, so use the
   // median over +/- 8 columns.  The second half of invBase[] is scratch.
   float32_t* tmp = invBase + nCols + 2;
   for(uint16_t c=0; c<nCols; c++)
      tmp[c] = invBase[c];
   for(int c=0; c<(int)nCols; c++)
      {
      float32_t w[17];
      int nw = 0;
      for(int k=c-8; k<=c+8; k++)
         if(k >= 0 && k < (int)nCols) w[nw++] = tmp[k];
      for(int i=1; i<nw; i++)        // Insertion sort, 17 values
         {
         float32_t x = w[i];
         int j = i - 1;
         while(j >= 0 && w[j] > x) { w[j+1] = w[j];  j--; }
         w[j+1] = x;
         }
      float32_t m = w[nw/2];
      invBase[c] = (m > 0.0f) ? 1.0f/m : 1.0f;
      }
   }

// ---------------------------------------------------------------------------
// Decoding
// ---------------------------------------------------------------------------

int RadioQ65Decoder::decode(q65Result* _results, int _maxResults) {
   if(state != Q65_READY)
      return -1;
   uint32_t t0 = millis();
   if(listDirty)
      {
      buildAP();
      buildList();
      listDirty = false;
      }
   int n = 0;
   bool rxDecoded = false;
   viewAvg = NULL;

   // Single period
   int nc = findCandidates(c0Lo, c0Hi, true);
   for(int i=0; i<nc && n<_maxResults; i++)
      {
      bool apOK = (fRx > 0.0f) ? cands[i].inRx : (i < 2);
      if(decodeCandidate(&cands[i], &_results[n], apOK, 1))
         {
         if(!alreadyHave(_results, n, _results[n].msg))
            {
            if(cands[i].inRx) rxDecoded = true;
            n++;
            }
         }
      }

   // Averaging, in the Rx window
   if(avgOn && fRx > 0.0f)
      {
      accumulateAverage();
      uint8_t na = nAvg[parity];
      if(!rxDecoded && na >= 2 && avg[parity] && n < _maxResults)
         {
         viewAvg = avg[parity];
         viewAvgScale = 1.0f/(float32_t)na;
         viewN = (float32_t)na;
         viewVar = 1.0f/(float32_t)na;
         float32_t bHz = binHz;
         int32_t cLo = (int32_t)((fRx - fTol)/bHz);
         int32_t cHi = (int32_t)((fRx + fTol)/bHz + 0.999f);
         if(cLo < c0Lo) cLo = c0Lo;
         if(cHi > c0Hi) cHi = c0Hi;
         int nca = findCandidates(cLo, cHi, false);
         for(int i=0; i<nca && n<_maxResults; i++)
            {
            if(decodeCandidate(&cands[i], &_results[n], true, na))
               {
               if(!alreadyHave(_results, n, _results[n].msg))
                  {
                  rxDecoded = true;
                  n++;
                  }
               break;
               }
            }
         viewAvg = NULL;
         viewN = 1.0f;
         viewVar = 1.0f;
         }
      if(rxDecoded && avgAutoClear)
         nAvg[parity] = 0;
      }

   state = Q65_IDLE;
   lastDecodeMs = millis() - t0;
   return n;
   }

bool RadioQ65Decoder::alreadyHave(q65Result* res, int n, const char* msg) {
   for(int i=0; i<n; i++)
      if(strcmp(res[i].msg, msg) == 0)
         return true;
   return false;
   }

// Sync search.  For each start row and tone 0 bin, sum the power at the 22
// sync positions, over windows of 1, 3, 5, 9 ... bins.  Keep the best
// start row and width for each bin, then the best separated peaks.
int RadioQ65Decoder::findCandidates(int32_t cLo, int32_t cHi, bool rxPriority) {
   nCands = 0;
   if(cHi < cLo) return 0;
   int32_t nc = cHi - cLo + 1;
   // Working space: invBase was allocated with 2*(nCols+2) floats; the
   // second half is free.  Use separate small buffers for the rest.
   float32_t* colSum = invBase + nCols + 2;    // Needs nCols+1
   float32_t* bestZ  = (float32_t*)malloc(nc*sizeof(float32_t));
   int16_t*   bestR  = (int16_t*)malloc(nc*sizeof(int16_t));
   uint8_t*   bestJ  = (uint8_t*)malloc(nc);
   if(!bestZ || !bestR || !bestJ)
      {
      if(bestZ) free(bestZ);
      if(bestR) free(bestR);
      if(bestJ) free(bestJ);
      return 0;
      }
   for(int32_t i=0; i<nc; i++) { bestZ[i] = -1.0e9f;  bestR[i] = 0;  bestJ[i] = 0; }

   int32_t sLo = cLo - jMax;  // Absolute bins summed
   int32_t sHi = cHi + jMax;
   if(sLo < col0) sLo = col0;
   if(sHi > col0 + nCols - 1) sHi = col0 + nCols - 1;
   int32_t ns = sHi - sLo + 1;
   float32_t vf = (h == 1) ? 1.8f : 1.2f;   // Variance factor, correlated bins

   for(int r0=0; r0<nR0; r0++)
      {
      // Prefix sums of the sync power over frequency
      colSum[0] = 0.0f;
      for(int32_t k=0; k<ns; k++)
         {
         float32_t s = 0.0f;
         for(int q=0; q<22; q++)
            s += L(r0 + nStep*kSync[q], sLo + k);
         colSum[k+1] = colSum[k] + s;
         }
      for(int32_t c=cLo; c<=cHi; c++)
         {
         for(int j=0; j<=jMax; j = (j < 2) ? j+1 : 2*j)
            {
            int32_t a = c - j - sLo;
            int32_t b = c + j - sLo + 1;
            if(a < 0 || b > ns) break;
            float32_t w = (float32_t)(2*j + 1);
            float32_t s = colSum[b] - colSum[a];
            float32_t z = (s - 22.0f*w)/sqrtf(22.0f*w*(j ? vf : 1.0f)*viewVar);
            if(z > bestZ[c - cLo])
               {
               bestZ[c - cLo] = z;
               bestR[c - cLo] = r0;
               bestJ[c - cLo] = j;
               }
            }
         }
      }

   // Pick separated peaks, best first.  Rx window candidates first.
   const float32_t zMin = 4.0f;
   for(int pick=0; pick<maxCand; pick++)
      {
      int32_t bi = -1;
      float32_t bz = zMin;
      bool bRx = false;
      for(int32_t i=0; i<nc; i++)
         {
         if(bestZ[i] < zMin) continue;
         float32_t f = ((float32_t)((cLo + i)*h) + 0.5f*(h - 1))*0.5f*getBaud();
         bool inRx = (fRx > 0.0f) && fabsf(f - fRx) <= fTol;
         bool better;
         if(rxPriority && inRx != bRx) better = inRx;
         else                         better = bestZ[i] > bz;
         if(bi < 0 || better)
            { bi = i;  bz = bestZ[i];  bRx = inRx; }
         }
      if(bi < 0)
         break;
      cands[nCands].r0 = bestR[bi];
      cands[nCands].c0 = cLo + bi;
      cands[nCands].j  = bestJ[bi];
      cands[nCands].z  = bestZ[bi];
      cands[nCands].inRx = bRx;
      nCands++;
      // Suppress this signal: within one tone spacing, or its sync width
      int32_t ex = (sp > bestJ[bi]) ? sp : bestJ[bi];
      if(ex < 2) ex = 2;
      for(int32_t i=bi-ex; i<=bi+ex; i++)
         if(i >= 0 && i < nc) bestZ[i] = -1.0e9f;
      }
   free(bestZ);  free(bestR);  free(bestJ);
   return nCands;
   }

// Signal to noise per symbol, in the window of half-width jw bins, from
// the sync symbols.  Noise is 1 per bin.
float32_t RadioQ65Decoder::estimateGamma(const cand* cd, int jw) {
   float32_t s = 0.0f;
   for(int q=0; q<22; q++)
      {
      int r = cd->r0 + nStep*kSync[q];
      for(int d=-jw; d<=jw; d++)
         s += L(r, cd->c0 + d);
      }
   float32_t g = s/22.0f - (float32_t)(2*jw + 1);
   if(g < 0.2f) g = 0.2f;
   return g;
   }

// Probabilities of the 64 values of each data symbol.
//   jw == 0:  AWGN (noncoherent) metric on the center bin.
//   jw >  0:  Rayleigh fading metric, bins weighted by an assumed
//             Gaussian Doppler spectrum of half-width jw bins.
void RadioQ65Decoder::computeIntrinsics(const cand* cd, int jw, float32_t gamma) {
   float32_t wgt[65];
   if(jw > 0)
      {
      float32_t sigma = 0.5f*(float32_t)jw;
      float32_t sum = 0.0f;
      for(int d=-jw; d<=jw; d++)
         {
         float32_t f = expf(-0.5f*(float32_t)(d*d)/(sigma*sigma));
         wgt[d + jw] = f;
         sum += f;
         }
      for(int d=-jw; d<=jw; d++)
         {
         float32_t gd = gamma*wgt[d + jw]/sum;
         wgt[d + jw] = gd/(1.0f + gd);
         }
      }
   float32_t lp[64];
   for(int i=0; i<63; i++)
      {
      int r = cd->r0 + nStep*gDataPos[i];
      float32_t mx = -1.0e30f;
      for(int t=0; t<64; t++)
         {
         int32_t c = cd->c0 + (t + 1)*sp;
         float32_t m;
         if(jw == 0 && viewAvg == NULL)
            m = logI0(2.0f*sqrtf(gamma*L(r, c)));
         else if(jw == 0)       // Average of n periods: sum of n linear metrics
            m = viewN*gamma/(1.0f + gamma)*L(r, c);
         else
            {
            m = 0.0f;
            for(int d=-jw; d<=jw; d++)
               m += wgt[d + jw]*L(r, c + d);
            m *= viewN;
            }
         lp[t] = m;
         if(m > mx) mx = m;
         }
      int v = (i < 13) ? i : i + 2;
      float32_t sum = 0.0f;
      for(int t=0; t<64; t++)
         {
         float32_t p = expf(lp[t] - mx);
         intr[v][t] = p;
         sum += p;
         }
      float32_t is = 1.0f/sum;
      for(int t=0; t<64; t++)
         intr[v][t] *= is;
      }
   // CRC symbols are not sent
   for(int v=13; v<15; v++)
      for(int t=0; t<64; t++)
         intr[v][t] = 1.0f/64.0f;
   // Bit 78 (the LSB of symbol 12) is always 0
   float32_t s = 0.0f;
   for(int t=0; t<64; t++)
      {
      if(t & 1) intr[12][t] = 0.0f;
      s += intr[12][t];
      }
   if(s > 0.0f)
      for(int t=0; t<64; t++) intr[12][t] /= s;
   }

// In-place Walsh-Hadamard transform, 64 points.  Applying it twice
// multiplies by 64.
void RadioQ65Decoder::wht64(float32_t* v) {
   for(int len=1; len<64; len<<=1)
      for(int i=0; i<64; i+=2*len)
         for(int k=i; k<i+len; k++)
            {
            float32_t a = v[k], b = v[k + len];
            v[k] = a + b;
            v[k + len] = a - b;
            }
   }

// Belief propagation over GF(64), serial schedule over the 50 checks.
// intr[][] must be set.  Returns true, with msg15[] = m[0..14], if a
// codeword with a correct CRC is found.
bool RadioQ65Decoder::bpDecode(uint8_t apType, uint8_t* msg15) {
   float32_t F[3][64];
   float32_t tmp[64];

   (void)apType;
   for(int e=0; e<149; e++)
      for(int x=0; x<64; x++)
         c2v[e][x] = 1.0f/64.0f;

   for(int it=0; it<maxIter; it++)
      {
      for(int j=0; j<50; j++)
         {
         int deg = gChkDeg[j];
         for(int s=0; s<deg; s++)
            {
            int v = gChkVar[j][s];
            int e = gChkEdge[j][s];
            // Variable to check: intrinsic times all other incoming
            for(int x=0; x<64; x++) tmp[x] = intr[v][x];
            for(int q=0; q<gVarDeg[v]; q++)
               {
               int e2 = gVarEdge[v][q];
               if(e2 == e) continue;
               float32_t mx = 0.0f;
               for(int x=0; x<64; x++)
                  {
                  tmp[x] *= c2v[e2][x];
                  if(tmp[x] > mx) mx = tmp[x];
                  }
               if(mx > 0.0f)
                  {
                  float32_t im = 1.0f/mx;
                  for(int x=0; x<64; x++) tmp[x] *= im;
                  }
               }
            // Permute by the check coefficient: value y = w*x
            const uint8_t* mw = gMul[gChkW[j][s]];
            for(int x=0; x<64; x++)
               F[s][mw[x]] = tmp[x];
            wht64(F[s]);
            }
         for(int s=0; s<deg; s++)
            {
            float32_t pr[64];
            bool first = true;
            for(int s2=0; s2<deg; s2++)
               {
               if(s2 == s) continue;
               if(first) { for(int k=0; k<64; k++) pr[k] = F[s2][k];  first = false; }
               else        for(int k=0; k<64; k++) pr[k] *= F[s2][k];
               }
            wht64(pr);      // Distribution of the sum of the others
            // Check to variable: x such that w*x = sum
            int e = gChkEdge[j][s];
            const uint8_t* mw = gMul[gChkW[j][s]];
            float32_t sum = 0.0f;
            for(int x=0; x<64; x++)
               {
               float32_t p = pr[mw[x]];
               if(p < 0.0f) p = 0.0f;
               p += 1.0e-20f;
               c2v[e][x] = p;
               sum += p;
               }
            float32_t is = 1.0f/sum;
            for(int x=0; x<64; x++) c2v[e][x] *= is;
            }
         }

      // Hard decisions and syndrome check
      for(int v=0; v<65; v++)
         {
         for(int x=0; x<64; x++) tmp[x] = intr[v][x];
         for(int q=0; q<gVarDeg[v]; q++)
            {
            int e2 = gVarEdge[v][q];
            float32_t mx = 0.0f;
            for(int x=0; x<64; x++)
               {
               tmp[x] *= c2v[e2][x];
               if(tmp[x] > mx) mx = tmp[x];
               }
            if(mx > 0.0f)
               {
               float32_t im = 1.0f/mx;
               for(int x=0; x<64; x++) tmp[x] *= im;
               }
            }
         int best = 0;
         for(int x=1; x<64; x++)
            if(tmp[x] > tmp[best]) best = x;
         hardDec[v] = best;
         }
      int unsat = 0;
      for(int j=0; j<50; j++)
         {
         uint8_t s = 0;
         for(int q=0; q<gChkDeg[j]; q++)
            s ^= gMul[gChkW[j][q]][hardDec[gChkVar[j][q]]];
         if(s) unsat++;
         }
      bool ok = (unsat == 0);
      // Give up early on attempts that are not converging
      if(!ok && it + 1 == bpAbortIter && unsat > bpAbortUnsat)
         return false;
      if(ok)
         {
         uint8_t c[2];
         crc12(hardDec, 13, c);
         if(c[0] == hardDec[13] && c[1] == hardDec[14] && (hardDec[12] & 1) == 0)
            {
            for(int i=0; i<15; i++) msg15[i] = hardDec[i];
            return true;
            }
         return false;    // A codeword, but the CRC failed
         }
      }
   return false;
   }

// z score of the power at a codeword's tones, over the window of the
// spread hypothesis.  The sync symbols are included if withSync.
float32_t RadioQ65Decoder::codewordZ(const cand* cd, int jw, const uint8_t* cw63, bool withSync) {
   float32_t s = 0.0f;
   int n = 0;
   for(int i=0; i<63; i++)
      {
      int r = cd->r0 + nStep*gDataPos[i];
      int32_t c = cd->c0 + (cw63[i] + 1)*sp;
      for(int d=-jw; d<=jw; d++)
         s += L(r, c + d);
      n++;
      }
   if(withSync)
      {
      for(int q=0; q<22; q++)
         {
         int r = cd->r0 + nStep*kSync[q];
         for(int d=-jw; d<=jw; d++)
            s += L(r, cd->c0 + d);
         n++;
         }
      }
   float32_t w = (float32_t)(2*jw + 1);
   float32_t vf = (jw && h == 1) ? 1.8f : 1.0f;
   return (s - n*w)/sqrtf(n*w*vf*viewVar);
   }

// Fraction of a centered tone's power that falls in a window of
// half-width jw stored bins.  Rectangular window, zero padded by 2.
float32_t RadioQ65Decoder::leakage(int jw) {
   float32_t s = 0.0f;
   int lo = -jw*h - (h - 1)/2 - h/2;
   int hi =  jw*h + h/2;
   for(int d=lo; d<=hi; d++)
      {
      float32_t x = 0.5f*(float32_t)d;     // Natural bins
      float32_t v = (d == 0) ? 1.0f : sinf(PI*x)/(PI*x);
      s += v*v;
      }
   return s;
   }

// Signal energy (above noise) at a codeword's tones, all 85 symbols, with
// the start row offset by dr and the frequency by dc bins.
float32_t RadioQ65Decoder::cwEnergy(const cand* cd, int jw, const uint8_t* cw63, int dr, int dc) {
   int r0 = cd->r0 + dr;
   if(r0 < 0 || r0 + nStep*84 >= (int)nRows)
      return -1.0e9f;
   float32_t s = 0.0f;
   for(int i=0; i<63; i++)
      {
      int r = r0 + nStep*gDataPos[i];
      int32_t c = cd->c0 + dc + (cw63[i] + 1)*sp;
      for(int d=-jw; d<=jw; d++)
         s += L(r, c + d);
      }
   for(int q=0; q<22; q++)
      for(int d=-jw; d<=jw; d++)
         s += L(r0 + nStep*kSync[q], cd->c0 + dc + d);
   return s - 85.0f*(float32_t)(2*jw + 1);
   }

// Parabolic peak position from three values, -0.5 to +0.5
static float32_t peakOffset(float32_t em, float32_t e0, float32_t ep) {
   if(em < -1.0e8f || ep < -1.0e8f) return 0.0f;
   float32_t den = em - 2.0f*e0 + ep;
   if(den >= 0.0f) return 0.0f;
   float32_t d = 0.5f*(em - ep)/den;
   if(d > 0.5f)  d = 0.5f;
   if(d < -0.5f) d = -0.5f;
   return d;
   }

void RadioQ65Decoder::fillResult(const cand* cd, int jw, const uint8_t* cw63,
         const uint8_t* msg13, uint8_t apType, uint8_t nAveraged, float32_t z,
         q65Result* res) {
   uint8_t a77[10];
   symbolsToPayload(msg13, a77);
   if(unpack77(a77, res->msg) < 0)
      strcpy(res->msg, "?");
   // Refine time and frequency between rows and bins, from the energy at
   // the decoded tones.  Then SNR, corrected for the remaining time offset.
   float32_t e0 = cwEnergy(cd, jw, cw63, 0, 0);
   float32_t dr = peakOffset(cwEnergy(cd, jw, cw63, -1, 0), e0, cwEnergy(cd, jw, cw63, 1, 0));
   float32_t dc = peakOffset(cwEnergy(cd, jw, cw63, 0, -1), e0, cwEnergy(cd, jw, cw63, 0, 1));
   float32_t tau = fabsf(dr)/(float32_t)nStep;          // Symbols
   float32_t g = e0/85.0f/leakage(jw)/((1.0f - tau)*(1.0f - tau));
   if(g < 0.001f) g = 0.001f;
   res->snr2500 = 10.0f*log10f(g*getBaud()/2500.0f);
   res->dt = dtMin + ((float32_t)cd->r0 + dr)*(float32_t)hop/6000.0f;
   res->freq = ((float32_t)(cd->c0*h) + 0.5f*(h - 1))*0.5f*getBaud() + dc*binHz;
   res->dopplerSpread = (jw == 0) ? 0.0f : 2.0f*jw*binHz;
   res->quality = z;
   res->apType = apType;
   res->nAvg = nAveraged;
   res->listDecode = (apType == 4);
   }

// Decode one candidate.  Tries several Doppler spread widths; for each,
// plain decoding, then AP types, then list decoding.
int RadioQ65Decoder::decodeCandidate(const cand* cd, q65Result* res,
                                     bool apAllowed, uint8_t nAveraged) {
   // Spread hypotheses, half-widths 0, 1, 2, 4, 8, 16, 32 bins up to
   // jMax, tried in order of closeness to the width found by sync.
   uint8_t hyp[8];
   int nh = 0;
   int all[8], na = 0;
   for(int j=0; j<=jMax; j = (j < 2) ? j+1 : 2*j)
      all[na++] = j;
   float32_t ls = log2f((float32_t)cd->j + 1.0f);
   bool used[8] = {false, false, false, false, false, false, false, false};
   for(int k=0; k<na && nh<maxHyp; k++)
      {
      int bi = -1;
      float32_t bd = 1.0e9f;
      for(int i=0; i<na; i++)
         {
         if(used[i]) continue;
         float32_t dd = fabsf(log2f((float32_t)all[i] + 1.0f) - ls);
         if(dd < bd) { bd = dd;  bi = i; }
         }
      used[bi] = true;
      hyp[nh++] = (uint8_t)all[bi];
      }
   // Minimum quality (z score) to accept, by AP type 0-4
   static const float32_t zMin[5] = { 7.0f, 8.0f, 8.0f, 8.5f, 6.5f };
   uint8_t msg15[15], cw63[63];

   for(int k=0; k<nh; k++)
      {
      int jw = hyp[k];
      float32_t g = estimateGamma(cd, jw);
      for(int ap=0; ap<=3; ap++)
         {
         if(ap > 0 && (!apAllowed || ap > maxAP || !apValid[ap])) continue;
         computeIntrinsics(cd, jw, g);
         if(ap > 0)
            {
            for(int sy=0; sy<13; sy++)
               {
               uint8_t mk = apMask[ap][sy];
               if(!mk) continue;
               uint8_t vl = apVal[ap][sy];
               float32_t s = 0.0f;
               for(int x=0; x<64; x++)
                  {
                  if((x ^ vl) & mk) intr[sy][x] = 0.0f;
                  s += intr[sy][x];
                  }
               if(s <= 0.0f)   // Should not happen; undo
                  for(int x=0; x<64; x++) intr[sy][x] = (((x ^ vl) & mk) == 0) ? 1.0f : 0.0f;
               else
                  for(int x=0; x<64; x++) intr[sy][x] /= s;
               }
            }
         if(bpDecode(ap, msg15))
            {
            encode(msg15, cw63);
            float32_t z = codewordZ(cd, jw, cw63, true);
            if(z >= zMin[ap])
               {
               fillResult(cd, jw, cw63, msg15, ap, nAveraged, z, res);
               if(res->msg[0] != '?')
                  return 1;
               }
            }
         }
      // List decoding
      if(listOn && apAllowed && nList > 0)
         {
         float32_t z1 = -1.0e9f, z2 = -1.0e9f;
         int i1 = -1;
         for(int i=0; i<nList; i++)
            {
            float32_t z = codewordZ(cd, jw, listCw[i], false);
            if(z > z1) { z2 = z1;  z1 = z;  i1 = i; }
            else if(z > z2) z2 = z;
            }
         if(i1 >= 0 && z1 >= zMin[4] && z1 - z2 >= 3.0f)
            {
            // Recover the 13 message symbols: they are the first 13
            // channel symbols (systematic code)
            float32_t zs = codewordZ(cd, jw, listCw[i1], true);
            fillResult(cd, jw, listCw[i1], listCw[i1], 4, nAveraged, zs, res);
            if(res->msg[0] != '?')
               return 1;
            }
         }
      }
   return 0;
   }

// Add this period's spectra near the Rx frequency to the average for its
// parity.  The average is reset if the configuration changed.
void RadioQ65Decoder::accumulateAverage(void) {
   int32_t a = (int32_t)((fRx - fTol)/binHz) - jMax - 1;
   int32_t b = (int32_t)((fRx + fTol)/binHz + 0.999f) + 64*sp + jMax + 1;
   if(a < col0) a = col0;
   if(b > col0 + nCols - 1) b = col0 + nCols - 1;
   if(b < a) return;
   uint32_t key = (uint32_t)periodSec*7919u + submode*131u + h*17u + nStep*3u
                + (uint32_t)a*104729u + (uint32_t)b*13u + nRows*65537u;
   uint16_t cols = (uint16_t)(b - a + 1);
   if(key != avgKey || cols != avgCols || nRows != avgRows)
      {
      for(int p=0; p<2; p++)
         {
         if(avg[p])
            {
#if defined(ARDUINO_TEENSY41)
            if(avgInPsram[p]) extmem_free(avg[p]); else
#endif
            free(avg[p]);
            avg[p] = NULL;
            }
         nAvg[p] = 0;
         }
      avgKey = key;
      avgCols = cols;
      avgRows = nRows;
      avgCol0 = a;
      }
   uint8_t p = parity;
   if(avg[p] == NULL)
      {
      uint32_t bytes = (uint32_t)avgRows*avgCols*sizeof(float32_t);
      avgInPsram[p] = false;
#if defined(ARDUINO_TEENSY41)
      if(psramMB > 0)
         {
         avg[p] = (float32_t*)extmem_malloc(bytes);
         avgInPsram[p] = (avg[p] != NULL);
         }
#endif
      if(avg[p] == NULL)
         avg[p] = (float32_t*)malloc(bytes);
      if(avg[p] == NULL)
         return;            // No memory; averaging not possible
      nAvg[p] = 0;
      }
   if(nAvg[p] == 0)
      memset(avg[p], 0, (uint32_t)avgRows*avgCols*sizeof(float32_t));
   float32_t* A = avg[p];
   // Beyond Q65_AVG_MAX periods, older periods are weighted down
   // (exponential forgetting), so the average follows changes and small
   // systematic errors in the noise level do not build up.
   float32_t keep = (nAvg[p] >= Q65_AVG_MAX) ? (float32_t)(Q65_AVG_MAX - 1)/(float32_t)Q65_AVG_MAX : 1.0f;
   for(uint16_t r=0; r<avgRows; r++)
      for(uint16_t k=0; k<avgCols; k++)
         {
         float32_t* a = &A[(uint32_t)r*avgCols + k];
         *a = keep*(*a) + L(r, avgCol0 + k);
         }
   if(nAvg[p] < Q65_AVG_MAX) nAvg[p]++;
   }

// Known message bits for AP types 1 (CQ), 2 (MyCall), 3 (MyCall DxCall).
// All assume a standard (i3=1) message.
void RadioQ65Decoder::buildAP(void) {
   int32_t nMy = (myCall[0]) ? pack28(myCall) : -1;
   int32_t nDx = (dxCall[0]) ? pack28(dxCall) : -1;
   for(int t=1; t<=3; t++)
      {
      uint8_t kb[77], kv[77];
      memset(kb, 0, 77);  memset(kv, 0, 77);
      int32_t n28a = -1, n28b = -1;
      if(t == 1) n28a = 2;
      else if(t == 2) n28a = nMy;
      else { n28a = nMy;  n28b = nDx; }
      apValid[t] = (n28a >= 0) && (t < 3 || n28b >= 0);
      if(!apValid[t]) continue;
      uint32_t a29 = ((uint32_t)n28a) << 1;
      for(int b=0; b<29; b++) { kb[b] = 1;  kv[b] = (a29 >> (28 - b)) & 1; }
      if(t == 3)
         {
         uint32_t b29 = ((uint32_t)n28b) << 1;
         for(int b=0; b<29; b++) { kb[29+b] = 1;  kv[29+b] = (b29 >> (28 - b)) & 1; }
         }
      kb[74] = 1; kv[74] = 0;        // i3 = 1
      kb[75] = 1; kv[75] = 0;
      kb[76] = 1; kv[76] = 1;
      for(int sy=0; sy<13; sy++)
         {
         uint8_t mk = 0, vl = 0;
         for(int u=0; u<6; u++)
            {
            int bit = 6*sy + u;
            mk <<= 1;  vl <<= 1;
            if(bit < 77 && kb[bit]) { mk |= 1;  vl |= kv[bit]; }
            }
         apMask[t][sy] = mk;
         apVal[t][sy] = vl;
         }
      }
   }

// Messages expected from DxCall to MyCall, for list decoding
void RadioQ65Decoder::buildList(void) {
   nList = 0;
   if(!myCall[0] || !dxCall[0]) return;
   if(pack28(myCall) < 0 || pack28(dxCall) < 0) return;
   char msg[40];
   uint8_t a77[10], sym[13];
   bool gridOK = strlen(dxGrid) == 4 && dxGrid[0] >= 'A' && dxGrid[0] <= 'R'
                 && dxGrid[1] >= 'A' && dxGrid[1] <= 'R' && is_digit(dxGrid[2])
                 && is_digit(dxGrid[3]);
   for(int k=0; k<112 && nList<Q65_LIST_MAX; k++)
      {
      if(k == 0)       sprintf(msg, "%s %s", myCall, dxCall);
      else if(k == 1)  sprintf(msg, "%s %s RRR", myCall, dxCall);
      else if(k == 2)  sprintf(msg, "%s %s RR73", myCall, dxCall);
      else if(k == 3)  sprintf(msg, "%s %s 73", myCall, dxCall);
      else if(k == 4)  { if(!gridOK) continue;  sprintf(msg, "%s %s %s", myCall, dxCall, dxGrid); }
      else if(k == 5)  { if(!gridOK) continue;  sprintf(msg, "CQ %s %s", dxCall, dxGrid); }
      else if(k < 57)  sprintf(msg, "%s %s %+03d", myCall, dxCall, k - 36);   // -30 to +20
      else if(k < 108) sprintf(msg, "%s %s R%+03d", myCall, dxCall, k - 87);  // R-30 to R+20
      else continue;
      if(k == 5)
         {
         // "CQ call grid": first call is the CQ token
         int32_t n28b = pack28(dxCall);
         uint16_t ig = packgrid(dxGrid);
         uint32_t n28a = 2u << 1;
         uint32_t nb = ((uint32_t)n28b) << 1;
         a77[0] = (n28a >> 21);
         a77[1] = (n28a >> 13);
         a77[2] = (n28a >> 5);
         a77[3] = (uint8_t)(n28a << 3) | (uint8_t)(nb >> 26);
         a77[4] = (nb >> 18);
         a77[5] = (nb >> 10);
         a77[6] = (nb >> 2);
         a77[7] = (uint8_t)(nb << 6) | (uint8_t)(ig >> 10);
         a77[8] = (ig >> 2);
         a77[9] = (uint8_t)(ig << 6) | (uint8_t)(1 << 3);
         }
      else if(pack77_1(msg, a77) < 0)
         continue;
      payloadToSymbols(a77, sym);
      encode(sym, listCw[nList]);
      strncpy(listMsg[nList], msg, 23);
      listMsg[nList][23] = 0;
      nList++;
      }
   }

// ---------------------------------------------------------------------------
// Q65 code: CRC-12 and encoder
// ---------------------------------------------------------------------------

uint8_t RadioQ65Decoder::gfMul(uint8_t a, uint8_t b) {
   return gMul[a & 63][b & 63];
   }

// CRC-12 over sz 6-bit symbols, LSB first, as RadioQ65Modulator_F32
void RadioQ65Decoder::crc12(const uint8_t* x, int sz, uint8_t* y) {
   uint16_t sr = 0;
   for(int k=0; k<sz; k++)
      {
      uint8_t t = x[k];
      for(int j=0; j<6; j++)
         {
         if((t ^ sr) & 0x01) sr = (sr >> 1) ^ Q65_CRC12_POLY;
         else                sr = (sr >> 1);
         t >>= 1;
         }
      }
   y[0] = sr & 0x3F;
   y[1] = (sr >> 6) & 0x3F;
   }

// 13 message symbols to the 63 transmitted symbols
void RadioQ65Decoder::encode(const uint8_t* msg13, uint8_t* cw63) {
   uint8_t m[15];
   for(int i=0; i<13; i++) m[i] = msg13[i];
   crc12(m, 13, &m[13]);
   uint8_t p = 0;
   for(int i=0; i<13; i++) cw63[i] = m[i];
   for(int j=0; j<50; j++)
      {
      p ^= gMul[kAccW[j]][m[kAccI[j]]];
      cw63[13 + j] = p;
      }
   }

// 77-bit payload (10 bytes, MSB first) to 13 six-bit symbols, with the
// 78th bit zero.
void RadioQ65Decoder::payloadToSymbols(const uint8_t* b77, uint8_t* sym13) {
   for(int s=0; s<13; s++)
      {
      uint8_t v = 0;
      for(int b=0; b<6; b++)
         {
         int bit = 6*s + b;
         v <<= 1;
         if(bit < 77 && (b77[bit/8] & (0x80 >> (bit % 8))))
            v |= 1;
         }
      sym13[s] = v;
      }
   }

void RadioQ65Decoder::symbolsToPayload(const uint8_t* sym13, uint8_t* b77) {
   memset(b77, 0, 10);
   for(int s=0; s<13; s++)
      for(int b=0; b<6; b++)
         {
         int bit = 6*s + b;
         if(bit < 77 && (sym13[s] & (0x20 >> b)))
            b77[bit/8] |= (0x80 >> (bit % 8));
         }
   }

// ---------------------------------------------------------------------------
// Mixed radix FFT (radix 2, 3, 4, 5, generic butterflies), after the
// structure of KISS FFT.  Input is read directly from the ring buffer:
// z[n] = x[2n] + j*x[2n+1] for n < nsps/2, zero above (zero padding).
// ---------------------------------------------------------------------------

bool RadioQ65Decoder::fftSetup(uint32_t _M) {
   if(fftOut && fftAllocM == _M)
      return true;
   if(fftOut) { free(fftOut);  fftOut = NULL; }
   if(cosTab) { free(cosTab);  cosTab = NULL; }
   fftAllocM = 0;
   uint32_t n4 = (2*_M)/4;
   fftOut = (float32_t*)malloc(2*_M*sizeof(float32_t));
   cosTab = (float32_t*)malloc((n4 + 1)*sizeof(float32_t));
   if(!fftOut || !cosTab)
      {
      if(fftOut) { free(fftOut);  fftOut = NULL; }
      if(cosTab) { free(cosTab);  cosTab = NULL; }
      return false;
      }
   for(uint32_t i=0; i<=n4; i++)
      cosTab[i] = (float32_t)cos(2.0*M_PI*(double)i/(double)(2*_M));
   // Factor: 4s first, then 2, 3, 5
   uint32_t n = _M;
   int nf = 0;
   int p = 4;
   while(n > 1 && nf < 15)
      {
      while(n % p)
         {
         if(p == 4)      p = 2;
         else if(p == 2) p = 3;
         else            p += 2;
         if(p > 5) return false;
         }
      n /= p;
      fftFactors[2*nf] = p;
      fftFactors[2*nf + 1] = n;
      nf++;
      }
   fftAllocM = _M;
   return true;
   }

// cos and sin of 2*pi*i/N, N = 2*M, from a quarter wave table
inline float32_t RadioQ65Decoder::cosN(uint32_t i) {
   uint32_t q = N >> 2;
   i %= N;
   if(i <= q)    return  cosTab[i];
   if(i <= 2*q)  return -cosTab[2*q - i];
   if(i <= 3*q)  return -cosTab[i - 2*q];
   return cosTab[4*q - i];
   }

inline float32_t RadioQ65Decoder::sinN(uint32_t i) {
   return cosN(i + 3*(N >> 2));
   }

inline void RadioQ65Decoder::fftInput(uint32_t idx, float32_t* re, float32_t* im) {
   if(idx >= (nsps >> 1)) { *re = 0.0f;  *im = 0.0f;  return; }
   uint32_t s = fftRowStart + 2*idx;
   float32_t k = 1.0f/ring->scale;
   *re = k*(float32_t)ring->buf[s & ring->mask];
   *im = k*(float32_t)ring->buf[(s + 1) & ring->mask];
   }

void RadioQ65Decoder::fftWork(float32_t* fout, uint32_t fIdx, uint32_t fstride, const int* factors) {
   int p = factors[0];
   int m = factors[1];
   if(m == 1)
      {
      for(int k=0; k<p; k++)
         {
         fftInput(fIdx, &fout[2*k], &fout[2*k + 1]);
         fIdx += fstride;
         }
      }
   else
      {
      for(int q=0; q<p; q++)
         {
         fftWork(fout + 2*q*m, fIdx, fstride*p, factors + 2);
         fIdx += fstride;
         }
      }
   fftButterfly(fout, fstride, p, m);
   }

void RadioQ65Decoder::fftButterfly(float32_t* fout, uint32_t fstride, int p, int m) {
   float32_t sr[5], si[5];
   for(int u=0; u<m; u++)
      {
      int k = u;
      for(int q1=0; q1<p; q1++) { sr[q1] = fout[2*k];  si[q1] = fout[2*k + 1];  k += m; }
      k = u;
      for(int q1=0; q1<p; q1++)
         {
         uint32_t tw = 0;
         float32_t ar = sr[0], ai = si[0];
         for(int q=1; q<p; q++)
            {
            tw += fstride*(uint32_t)k;
            if(tw >= M) tw -= M;
            float32_t wr = cosN(2*tw), wi = -sinN(2*tw);
            ar += sr[q]*wr - si[q]*wi;
            ai += sr[q]*wi + si[q]*wr;
            }
         fout[2*k] = ar;
         fout[2*k + 1] = ai;
         k += m;
         }
      }
   }

// ---------------------------------------------------------------------------
// Information
// ---------------------------------------------------------------------------

void RadioQ65Decoder::printInfo(void) {
   char name[12];
   getModeName(name);
   Serial.print("Q65 Decoder         "); Serial.println(name);
   Serial.print("State               "); Serial.println(state);
   Serial.print("PSRAM, MB           "); Serial.println(psramMB);
   Serial.print("Ring buffer, s      ");
   if(ring && ring->buf) Serial.println((float32_t)ring->size/6000.0f, 2);
   else                  Serial.println("not allocated");
   Serial.print("Symbol time, s      "); Serial.println(getSymbolTime_s(), 4);
   Serial.print("Tone spacing, Hz    "); Serial.println(getToneSpacing_Hz(), 4);
   Serial.print("Time steps/symbol   "); Serial.println(nStep);
   Serial.print("DT range, s         "); Serial.print(dtMin, 2); Serial.print(" to "); Serial.println(dtMax, 2);
   Serial.print("Rx freq, tol, Hz    "); Serial.print(fRx, 1); Serial.print(", "); Serial.println(fTol, 1);
   if(spec)
      {
      Serial.print("Search, Hz          ");
      Serial.print((float32_t)c0Lo*binHz, 1); Serial.print(" to ");
      Serial.println((float32_t)c0Hi*binHz, 1);
      Serial.print("Rx window only      "); Serial.println(rxOnlyInUse ? "yes" : "no");
      Serial.print("Bin width, Hz       "); Serial.println(binHz, 4);
      Serial.print("Spectra, rows x cols "); Serial.print(nRows); Serial.print(" x "); Serial.println(nCols);
      Serial.print("Spectra, bytes      "); Serial.print(spectraBytes);
      Serial.println(specInPsram ? " (PSRAM)" : " (RAM)");
      Serial.print("Max spread tried, Hz "); Serial.println(2.0f*jMax*binHz, 2);
      }
   else
      Serial.println("Spectra not allocated (allocated by startPeriod())");
   Serial.print("Averaging           "); Serial.print(avgOn ? "on, n = " : "off");
   if(avgOn) { Serial.print(nAvg[0]); Serial.print(", "); Serial.print(nAvg[1]); }
   Serial.println();
   Serial.print("List entries        "); Serial.println(nList);
   Serial.print("Overruns            "); Serial.println(overruns);
   Serial.print("Last decode, ms     "); Serial.println(lastDecodeMs);
   if(ring && ring->buf && ring->size < nsps + 18000)
      Serial.println("WARNING: ring buffer may be too small; use a larger begin() size.");
   }

// ---------------------------------------------------------------------------
// 77-bit message packing and unpacking.  From Karlis Goba's ft8_lib, MIT
// License, Copyright (c) 2018 Karlis Goba, as in radioFT8Modulator_F32 and
// the FT8Receive example.
// ---------------------------------------------------------------------------

static const char A1s[38] = " 0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZ";
static const char A2s[37] = "0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZ";
static const char A3s[11] = "0123456789";
static const char A4s[28] = " ABCDEFGHIJKLMNOPQRSTUVWXYZ";
#define Q65_NTOKENS  2063592UL
#define Q65_MAX22    4194304UL
#define Q65_MAXGRID4 32400U

int32_t RadioQ65Decoder::pack28(const char* callsign) {
   if(starts_with(callsign, "DE "))   return 0;
   if(starts_with(callsign, "QRZ "))  return 1;
   if(starts_with(callsign, "CQ "))   return 2;
   char c6[6] = {' ', ' ', ' ', ' ', ' ', ' '};
   int length = 0;
   while(callsign[length] != ' ' && callsign[length] != 0)
      length++;
   if(starts_with(callsign, "3DA0") && length <= 7)
      {
      memcpy(c6, "3D0", 3);
      memcpy(c6 + 3, callsign + 4, length - 4);
      }
   else if(starts_with(callsign, "3X") && is_letter(callsign[2]) && length <= 7)
      {
      memcpy(c6, "Q", 1);
      memcpy(c6 + 1, callsign + 2, length - 2);
      }
   else
      {
      if(is_digit(callsign[2]) && length <= 6)
         memcpy(c6, callsign, length);
      else if(is_digit(callsign[1]) && length <= 5)
         memcpy(c6 + 1, callsign, length);
      }
   int i0, i1, i2, i3, i4, i5;
   if((i0 = char_index(A1s, c6[0])) >= 0 && (i1 = char_index(A2s, c6[1])) >= 0 &&
      (i2 = char_index(A3s, c6[2])) >= 0 && (i3 = char_index(A4s, c6[3])) >= 0 &&
      (i4 = char_index(A4s, c6[4])) >= 0 && (i5 = char_index(A4s, c6[5])) >= 0)
      {
      int32_t n28 = i0;
      n28 = n28*36 + i1;
      n28 = n28*10 + i2;
      n28 = n28*27 + i3;
      n28 = n28*27 + i4;
      n28 = n28*27 + i5;
      return Q65_NTOKENS + Q65_MAX22 + n28;
      }
   return -1;
   }

uint16_t RadioQ65Decoder::packgrid(const char* grid4) {
   if(grid4 == 0)                return Q65_MAXGRID4 + 1;
   if(strcmp(grid4, "RRR") == 0)  return Q65_MAXGRID4 + 2;
   if(strcmp(grid4, "RR73") == 0) return Q65_MAXGRID4 + 3;
   if(strcmp(grid4, "73") == 0)   return Q65_MAXGRID4 + 4;
   if(grid4[0] >= 'A' && grid4[0] <= 'R' && grid4[1] >= 'A' && grid4[1] <= 'R' &&
      is_digit(grid4[2]) && is_digit(grid4[3]))
      {
      uint16_t ig = (grid4[0] - 'A');
      ig = ig*18 + (grid4[1] - 'A');
      ig = ig*10 + (grid4[2] - '0');
      ig = ig*10 + (grid4[3] - '0');
      return ig;
      }
   if(grid4[0] == 'R')
      {
      int dd = dd_to_int(grid4 + 1, 3);
      return (Q65_MAXGRID4 + 35 + dd) | 0x8000;
      }
   int dd = dd_to_int(grid4, 3);
   return Q65_MAXGRID4 + 35 + dd;
   }

int RadioQ65Decoder::pack77_1(const char* msg, uint8_t* b77) {
   const char* s1 = strchr(msg, ' ');
   if(s1 == 0) return -1;
   int32_t n28a = pack28(msg);
   int32_t n28b = pack28(s1 + 1);
   if(n28a < 0 || n28b < 0) return -1;
   uint16_t igrid4;
   const char* s2 = strchr(s1 + 1, ' ');
   if(s2 != 0) igrid4 = packgrid(s2 + 1);
   else        igrid4 = packgrid(0);
   uint8_t i3 = 1;
   n28a <<= 1;
   n28b <<= 1;
   b77[0] = (n28a >> 21);
   b77[1] = (n28a >> 13);
   b77[2] = (n28a >> 5);
   b77[3] = (uint8_t)(n28a << 3) | (uint8_t)(n28b >> 26);
   b77[4] = (n28b >> 18);
   b77[5] = (n28b >> 10);
   b77[6] = (n28b >> 2);
   b77[7] = (uint8_t)(n28b << 6) | (uint8_t)(igrid4 >> 10);
   b77[8] = (igrid4 >> 2);
   b77[9] = (uint8_t)(igrid4 << 6) | (uint8_t)(i3 << 3);
   return 0;
   }

int RadioQ65Decoder::unpack28(uint32_t n28, uint8_t ip, uint8_t i3, char* result) {
   if(n28 < Q65_NTOKENS)
      {
      if(n28 <= 2)
         {
         if(n28 == 0) strcpy(result, "DE");
         if(n28 == 1) strcpy(result, "QRZ");
         if(n28 == 2) strcpy(result, "CQ");
         return 0;
         }
      if(n28 <= 1002)
         {
         strcpy(result, "CQ ");
         int_to_dd(result + 3, n28 - 3, 3, false);
         return 0;
         }
      if(n28 <= 532443UL)
         {
         uint32_t n = n28 - 1003;
         char aaaa[5];
         aaaa[4] = 0;
         for(int i=3; ; --i)
            {
            aaaa[i] = charn(n % 27, 4);
            if(i == 0) break;
            n /= 27;
            }
         strcpy(result, "CQ ");
         char* t = aaaa;
         while(*t == ' ') t++;
         strcat(result, t);
         return 0;
         }
      return -1;
      }
   n28 -= Q65_NTOKENS;
   if(n28 < Q65_MAX22)
      {
      // 22-bit hash; no hash table, show the number
      result[0] = '<';
      int_to_dd(result + 1, n28, 7, false);
      result[8] = '>';
      result[9] = 0;
      return 0;
      }
   uint32_t n = n28 - Q65_MAX22;
   char cs[7];
   cs[6] = 0;
   cs[5] = charn(n % 27, 4);  n /= 27;
   cs[4] = charn(n % 27, 4);  n /= 27;
   cs[3] = charn(n % 27, 4);  n /= 27;
   cs[2] = charn(n % 10, 3);  n /= 10;
   cs[1] = charn(n % 36, 2);  n /= 36;
   cs[0] = charn(n % 37, 1);
   strcpy(result, trim(cs));
   if(strlen(result) == 0) return -1;
   if(ip)
      {
      if(i3 == 1)      strcat(result, "/R");
      else if(i3 == 2) strcat(result, "/P");
      }
   return 0;
   }

int RadioQ65Decoder::unpackType1(const uint8_t* a77, uint8_t i3, char* f1, char* f2, char* f3) {
   uint32_t n28a, n28b;
   uint16_t igrid4;
   uint8_t ir;
   n28a  = ((uint32_t)a77[0] << 21);
   n28a |= ((uint32_t)a77[1] << 13);
   n28a |= ((uint32_t)a77[2] << 5);
   n28a |= (a77[3] >> 3);
   n28b  = ((uint32_t)(a77[3] & 0x07) << 26);
   n28b |= ((uint32_t)a77[4] << 18);
   n28b |= ((uint32_t)a77[5] << 10);
   n28b |= ((uint32_t)a77[6] << 2);
   n28b |= (a77[7] >> 6);
   ir      = ((a77[7] & 0x20) >> 5);
   igrid4  = ((a77[7] & 0x1F) << 10);
   igrid4 |= (a77[8] << 2);
   igrid4 |= (a77[9] >> 6);
   if(unpack28(n28a >> 1, n28a & 0x01, i3, f1) < 0) return -1;
   if(unpack28(n28b >> 1, n28b & 0x01, i3, f2) < 0) return -2;
   if(igrid4 <= Q65_MAXGRID4)
      {
      char* dst = f3;
      uint16_t n = igrid4;
      if(ir > 0) { strcpy(dst, "R ");  dst += 2; }
      dst[4] = 0;
      dst[3] = '0' + (n % 10);  n /= 10;
      dst[2] = '0' + (n % 10);  n /= 10;
      dst[1] = 'A' + (n % 18);  n /= 18;
      dst[0] = 'A' + (n % 18);
      }
   else
      {
      int irpt = igrid4 - Q65_MAXGRID4;
      if(irpt == 1)      f3[0] = 0;
      else if(irpt == 2) strcpy(f3, "RRR");
      else if(irpt == 3) strcpy(f3, "RR73");
      else if(irpt == 4) strcpy(f3, "73");
      else if(irpt >= 5)
         {
         char* dst = f3;
         if(ir > 0) *dst++ = 'R';
         int_to_dd(dst, irpt - 35, 2, true);
         }
      }
   return 0;
   }

int RadioQ65Decoder::unpackText(const uint8_t* a71, char* text) {
   uint8_t b71[9];
   uint8_t carry = 0;
   for(int i=0; i<9; ++i)
      {
      b71[i] = carry | (a71[i] >> 1);
      carry = (a71[i] & 1) ? 0x80 : 0;
      }
   char c14[14];
   c14[13] = 0;
   for(int idx=12; idx>=0; --idx)
      {
      uint16_t rem = 0;
      for(int i=0; i<9; ++i)
         {
         rem = (rem << 8) | b71[i];
         b71[i] = rem/42;
         rem = rem % 42;
         }
      c14[idx] = charn(rem, 0);
      }
   strcpy(text, trim(c14));
   return 0;
   }

int RadioQ65Decoder::unpackNonstandard(const uint8_t* a77, char* f1, char* f2, char* f3) {
   uint32_t n12, iflip, nrpt, icq;
   uint64_t n58;
   n12  = (a77[0] << 4);
   n12 |= (a77[1] >> 4);
   n58  = ((uint64_t)(a77[1] & 0x0F) << 54);
   n58 |= ((uint64_t)a77[2] << 46);
   n58 |= ((uint64_t)a77[3] << 38);
   n58 |= ((uint64_t)a77[4] << 30);
   n58 |= ((uint64_t)a77[5] << 22);
   n58 |= ((uint64_t)a77[6] << 14);
   n58 |= ((uint64_t)a77[7] << 6);
   n58 |= ((uint64_t)a77[8] >> 2);
   iflip = (a77[8] >> 1) & 0x01;
   nrpt  = ((a77[8] & 0x01) << 1);
   nrpt |= (a77[9] >> 7);
   icq   = ((a77[9] >> 6) & 0x01);
   char c11[12];
   c11[11] = 0;
   for(int i=10; ; --i)
      {
      c11[i] = charn(n58 % 38, 5);
      if(i == 0) break;
      n58 /= 38;
      }
   char call3[15];
   call3[0] = '<';
   int_to_dd(call3 + 1, n12, 4, false);
   call3[5] = '>';
   call3[6] = 0;
   char* call1 = iflip ? c11 : call3;
   char* call2 = iflip ? call3 : c11;
   if(icq == 0)
      {
      strcpy(f1, trim(call1));
      if(nrpt == 1)      strcpy(f3, "RRR");
      else if(nrpt == 2) strcpy(f3, "RR73");
      else if(nrpt == 3) strcpy(f3, "73");
      else               f3[0] = 0;
      }
   else
      {
      strcpy(f1, "CQ");
      f3[0] = 0;
      }
   strcpy(f2, trim(call2));
   return 0;
   }

// Returns 0 on success, negative for an unsupported or invalid message
int RadioQ65Decoder::unpack77(const uint8_t* a77, char* message) {
   char f1[20], f2[20], f3[12];
   uint8_t n3 = ((a77[8] << 2) & 0x04) | ((a77[9] >> 6) & 0x03);
   uint8_t i3 = (a77[9] >> 3) & 0x07;
   int rc = -1;
   f1[0] = f2[0] = f3[0] = 0;
   if(i3 == 0 && n3 == 0)
      {
      rc = unpackText(a77, f1);
      strcpy(message, f1);
      return rc;
      }
   else if(i3 == 1 || i3 == 2)
      rc = unpackType1(a77, i3, f1, f2, f3);
   else if(i3 == 4)
      rc = unpackNonstandard(a77, f1, f2, f3);
   if(rc < 0)
      return rc;
   char* dst = message;
   strcpy(dst, f1);  dst += strlen(f1);
   *dst++ = ' ';
   strcpy(dst, f2);  dst += strlen(f2);
   if(f3[0])
      {
      *dst++ = ' ';
      strcpy(dst, f3);
      }
   else
      *dst = 0;
   return 0;
   }

char RadioQ65Decoder::charn(int c, int table_idx) {
   if(table_idx != 2 && table_idx != 3)
      {
      if(c == 0) return ' ';
      c -= 1;
      }
   if(table_idx != 4)
      {
      if(c < 10) return '0' + c;
      c -= 10;
      }
   if(table_idx != 3)
      {
      if(c < 26) return 'A' + c;
      c -= 26;
      }
   if(table_idx == 0)
      {
      if(c < 5) return "+-./?"[c];
      }
   else if(table_idx == 5)
      {
      if(c == 0) return '/';
      }
   return '_';
   }

void RadioQ65Decoder::int_to_dd(char* str, int value, int width, bool full_sign) {
   if(value < 0)
      {
      *str++ = '-';
      value = -value;
      }
   else if(full_sign)
      *str++ = '+';
   int divisor = 1;
   for(int i=0; i<width-1; ++i)
      divisor *= 10;
   while(divisor >= 1)
      {
      int digit = value/divisor;
      *str++ = '0' + digit;
      value -= digit*divisor;
      divisor /= 10;
      }
   *str = 0;
   }

int RadioQ65Decoder::dd_to_int(const char* str, int length) {
   int result = 0;
   bool negative;
   int i;
   if(str[0] == '-') { negative = true;  i = 1; }
   else              { negative = false; i = (str[0] == '+') ? 1 : 0; }
   while(i < length)
      {
      if(str[i] == 0 || !is_digit(str[i])) break;
      result = 10*result + (str[i] - '0');
      ++i;
      }
   return negative ? -result : result;
   }

char* RadioQ65Decoder::trim(char* str) {
   while(*str == ' ') str++;
   int idx = strlen(str) - 1;
   while(idx >= 0 && str[idx] == ' ') str[idx--] = 0;
   return str;
   }

bool RadioQ65Decoder::starts_with(const char* s, const char* prefix) {
   return 0 == memcmp(s, prefix, strlen(prefix));
   }

bool RadioQ65Decoder::is_digit(char c) {
   return (c >= '0') && (c <= '9');
   }

bool RadioQ65Decoder::is_letter(char c) {
   return ((c >= 'A') && (c <= 'Z')) || ((c >= 'a') && (c <= 'z'));
   }

int RadioQ65Decoder::char_index(const char* s, char c) {
   for(int i=0; *s; ++i, ++s)
      if(c == *s) return i;
   return -1;
   }
