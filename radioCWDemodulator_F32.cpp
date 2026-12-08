/*
 * radioCWDemodulator_F32.cpp   Morse code (CW) reader.
 * MIT License.  Copyright (c) 2026 Bob Larkin.  See radioCWDemodulator_F32.h
 * for the license, the description and the credits.
 */

#include "radioCWDemodulator_F32.h"

#define CWD_DEAD    -1.0e30f
#define CWD_ROOTC    0          // Node: after a character space
#define CWD_ROOTW    1          // Node: after a word space (and the start)
#define CWD_UNKNOWN_LOGP  -8.0f // Log prior of a code that is not a character
// Tick power below this is digital silence (zeros from a source that is
// not yet running, or muted), far under any real noise floor.  It must not
// set the space level, or the first real noise would read as one endless mark.
#define CWD_SILENT_P  1.0e-14f
// A mark longer than this, s, is not Morse (a dash at 3 WPM is 1.2 s).
// The space level then rises, so a noise floor that has gone up is learned.
#define CWD_LONG_KEY  1.5f

// ---------------- Morse table and character preferences ----------------
// Relative frequency in amateur radio text, roughly.  Only the logarithm
// matters, and only when the language weight is not 0.
struct cwdTableEntry { const char* tok; const char* code; float32_t freq; };
static const cwdTableEntry cwdTable[] = {
   {"E",".",100}, {"T","-",75}, {"A",".-",70}, {"O","---",70}, {"N","-.",65},
   {"I","..",60}, {"S","...",60}, {"R",".-.",60}, {"H","....",35}, {"L",".-..",35},
   {"D","-..",35}, {"C","-.-.",30}, {"U","..-",25}, {"M","--",25}, {"K","-.-",20},
   {"W",".--",20}, {"F","..-.",20}, {"G","--.",18}, {"Y","-.--",18}, {"P",".--.",18},
   {"B","-...",13}, {"V","...-",10}, {"Q","--.-",8}, {"X","-..-",4}, {"J",".---",3},
   {"Z","--..",3},
   {"0","-----",8}, {"1",".----",8}, {"2","..---",8}, {"3","...--",8}, {"4","....-",8},
   {"5",".....",15}, {"6","-....",6}, {"7","--...",7}, {"8","---..",7}, {"9","----.",12},
   {".",".-.-.-",2}, {",","--..--",2}, {"?","..--..",5}, {"/","-..-.",4},
   {"'",".----.",0.3f}, {"-","-....-",0.5f}, {"\"",".-..-.",0.2f}, {":","---...",0.2f},
   {";","-.-.-.",0.1f}, {"@",".--.-.",0.1f},
   {"<AR>",".-.-.",3}, {"<BT>","-...-",4}, {"<KN>","-.--.",2}, {"<AS>",".-...",0.5f},
   {"<SK>","...-.-",2}, {"<HH>","........",0.3f},
   };
static const int cwdTableSize = sizeof(cwdTable)/sizeof(cwdTable[0]);

// ---------------- Setup ----------------
void radioCWDemodulator_F32::initDemod(float32_t fs) {
   pitch = 600.0f;      searchHz = 100.0f;
   minWpm = 5.0f;       maxWpm = 60.0f;
   latencySec = 1.0f;   acqMarks = 16;     acqMaxSec = 10.0f;  acqMinSec = 4.0f;
   newGapSec = 1.5f;    langWeight = 1.0f; squelch_dB = 6.0f;  minInBand_dB = 8.5f;
   adaptRate = 1.0f;    minCharSp = 0.0f;
   prosignChars = false;
   ringHead = 0;
   buildTree();
   // FFT tables
   for(int k=0; k<CWD_FFT/2; k++)
      {
      twC[k] =  cosf(2.0f*PI*k/CWD_FFT);
      twS[k] = -sinf(2.0f*PI*k/CWD_FFT);
      }
   for(int n=0; n<CWD_FFT; n++)
      hann[n] = 0.5f - 0.5f*cosf(2.0f*PI*n/CWD_FFT);
   setSampleRate_Hz(fs);
   }

bool radioCWDemodulator_F32::setSampleRate_Hz(float32_t fs_Hz) {
   bool ok = (fs_Hz >= 8000.0f && fs_Hz <= 192000.0f);
   sampleRate_Hz = constrain(fs_Hz, 8000.0f, 192000.0f);
   dec1 = (int)(sampleRate_Hz/1000.0f + 0.5f);
   tickSec = 2.0f*dec1/sampleRate_Hz;
   designFIR();
   setPitch(pitch, searchHz);
   reset();
   return ok;
   }

void radioCWDemodulator_F32::setPitch(float32_t pitch_Hz, float32_t search_Hz) {
   pitch = constrain(pitch_Hz, 100.0f, 0.45f*sampleRate_Hz);
   searchHz = constrain(search_Hz, 10.0f, 100.0f);
   float32_t w = 2.0f*PI*pitch/sampleRate_Hz;
   ncoDC = cosf(w);
   ncoDS = -sinf(w);                 // Mix down: multiply by exp(-jwt)
   }

void radioCWDemodulator_F32::setSpeedLimits(float32_t lo, float32_t hi) {
   minWpm = constrain(lo, 3.0f, 80.0f);
   maxWpm = constrain(hi, 3.0f, 80.0f);
   if(maxWpm < minWpm + 1.0f)  maxWpm = minWpm + 1.0f;
   }

// Lowpass for the 1 kHz to 500 Hz decimation: windowed sinc, cutoff
// 200 Hz, Blackman.  Flat to about 130 Hz, down a lot by 270 Hz.
void radioCWDemodulator_F32::designFIR(void) {
   const int M = CWD_FIR_TAPS;
   float32_t sum = 0.0f;
   for(int n=0; n<M; n++)
      {
      float32_t k = n - 0.5f*(M - 1);
      float32_t x = 2.0f*PI*0.2f*k;
      float32_t h = (k == 0.0f) ? 1.0f : sinf(x)/x;
      float32_t w = 0.42f - 0.5f*cosf(2.0f*PI*n/(M - 1)) + 0.08f*cosf(4.0f*PI*n/(M - 1));
      firH[n] = h*w;
      sum += firH[n];
      }
   firG2 = 0.0f;
   for(int n=0; n<M; n++)  { firH[n] /= sum;  firG2 += firH[n]*firH[n]; }
   }

void radioCWDemodulator_F32::buildTree(void) {
   nNodes = 2;
   for(int i=0; i<CWD_MAX_NODES; i++)
      { nodes[i].child[0] = nodes[i].child[1] = -1;  nodes[i].tok = -1;  nodes[i].last = 0;  nodes[i].depth = 0; }
   float32_t total = 0.0f;
   nTok = 0;
   for(int t=0; t<cwdTableSize && nTok<64; t++)
      {
      const char* c = cwdTable[t].code;
      int s = CWD_ROOTC;
      for(int i=0; c[i]; i++)
         {
         int b = (c[i] == '-');
         if(nodes[s].child[b] < 0)
            {
            if(nNodes >= CWD_MAX_NODES - 1)  break;
            nodes[nNodes].last = b;
            nodes[nNodes].depth = nodes[s].depth + 1;
            nodes[s].child[b] = nNodes++;
            }
         s = nodes[s].child[b];
         }
      nodes[s].tok = nTok;
      tokStr[nTok] = cwdTable[t].tok;
      tokLogP[nTok] = cwdTable[t].freq;
      total += cwdTable[t].freq;
      nTok++;
      }
   // Log probability, less the entropy, so common characters are
   // above 0 and rare ones below.
   float32_t H = 0.0f;
   for(int t=0; t<nTok; t++)
      {
      float32_t p = tokLogP[t]/total;
      tokLogP[t] = logf(p);
      H -= p*tokLogP[t];
      }
   for(int t=0; t<nTok; t++)  tokLogP[t] += H;
   // Both roots have the same children.  A last "junk" node takes any
   // code that is not in the table (and loops on itself), so no path dies.
   nodes[CWD_ROOTW].child[0] = nodes[CWD_ROOTC].child[0];
   nodes[CWD_ROOTW].child[1] = nodes[CWD_ROOTC].child[1];
   int J = nNodes++;
   for(int s=0; s<nNodes; s++)
      for(int b=0; b<2; b++)
         if(nodes[s].child[b] < 0)  nodes[s].child[b] = J;
   }

void radioCWDemodulator_F32::reset(void) {
   __disable_irq();
   ncoC = 1.0f;  ncoS = 0.0f;  accI = accQ = 0.0f;  accN = 0;
   for(int i=0; i<CWD_FIR_TAPS; i++)  firI[i] = firQ[i] = 0.0f;
   firIdx = 0;  firPhase = 0;
   ringHead = 0;
   __enable_irq();
   for(int p=0; p<CWD_PROFILES; p++)  prof[p].valid = false;
   useCounter = 0;
   outHead = outTail = 0;
   nChars = 0;  nAcq = 0;
   lastWasSpace = true;
   resetService();
   }

void radioCWDemodulator_F32::resetService(void) {
   procTick = ringHead;
   state = CWD_STATE_SEARCH;
   modelDefault(&model, 1.2f/20.0f);
   modelValid = false;
   curProf = -1;
   pAvgInit = false;
   nextFFT = procTick + CWD_FFT;
   peakdB = 0.0f;  peakDf = 0.0f;
   sqOpen = (squelch_dB <= 0.0f);
   sqClosedTick = procTick;
   jumpCount = 0;
   detInit(&det, 0.0f, 6, procTick);
   snrSum[0] = snrSum[1] = snrN[0] = snrN[1] = 0.0f;
   gqn = 0;
   viterbiReset();
   }

// ---------------- update(): mix down and decimate ----------------
void radioCWDemodulator_F32::update(void) {
   audio_block_f32_t *block = AudioStream_F32::receiveReadOnly_f32(0);
   if(!block)  return;
   for(int i=0; i<block->length; i++)
      {
      float32_t x = block->data[i];
      accI += x*ncoC;
      accQ += x*ncoS;
      float32_t c = ncoC*ncoDC - ncoS*ncoDS;
      ncoS = ncoC*ncoDS + ncoS*ncoDC;
      ncoC = c;
      if(++accN >= dec1)
         {
         firI[firIdx] = accI/dec1;
         firQ[firIdx] = accQ/dec1;
         accI = accQ = 0.0f;  accN = 0;
         if(++firIdx >= CWD_FIR_TAPS)  firIdx = 0;
         if(++firPhase >= 2)
            {
            firPhase = 0;
            float32_t yi = 0.0f, yq = 0.0f;
            int j = firIdx;
            for(int k=0; k<CWD_FIR_TAPS; k++)
               {
               yi += firH[k]*firI[j];
               yq += firH[k]*firQ[j];
               if(++j >= CWD_FIR_TAPS)  j = 0;
               }
            uint32_t h = ringHead;
            ringI[h & (CWD_RING_TICKS - 1)] = yi;
            ringQ[h & (CWD_RING_TICKS - 1)] = yq;
            ringHead = h + 1;
            }
         }
      }
   // Keep the oscillator on the unit circle
   float32_t g = 1.5f - 0.5f*(ncoC*ncoC + ncoS*ncoS);
   ncoC *= g;  ncoS *= g;
   AudioStream_F32::release(block);
   }

// ---------------- Detector ----------------
void radioCWDemodulator_F32::detInit(cwdDet* d, float32_t df, int lc, uint32_t startTick) {
   d->df = df;
   d->rc = 1.0f;  d->rs = 0.0f;
   float32_t w = 2.0f*PI*df*tickSec;
   d->dc = cosf(w);  d->ds = -sinf(w);
   d->lc = constrain(lc, 2, CWD_MAX_LC);
   for(int i=0; i<CWD_MAX_LC; i++)  d->bi[i] = d->bq[i] = 0.0f;
   d->bix = 0;  d->si = d->sq = 0.0f;
   d->pm = d->pn = 0.0f;
   d->key = false;
   d->runStart = (float32_t)startTick;
   d->lastA = 0.0f;
   d->tick = startTick;
   d->nTicks = 0;
   d->openSent = false;
   d->marks = 0;
   d->sumP = 0.0f;  d->nP = 0;
   d->tCross = -1.0f;
   detSetLong(d);
   }

// A space longer than this is sent to the decoder as finished ("open"),
// so the last character comes out without waiting for the next mark.
void radioCWDemodulator_F32::detSetLong(cwdDet* d) {
   float32_t w = expf(model.s + model.r[CWD_WSP]);
   float32_t c = expf(model.s + model.r[CWD_CSP]);
   float32_t t = 1.6f*w;
   if(t < 1.5f*c)  t = 1.5f*c;
   if(t < 0.25f)   t = 0.25f;
   float32_t gap = newGapSec;
   if(gap < 2.5f*w)  gap = 2.5f*w;
   if(t > 0.9f*gap)  t = 0.9f*gap;
   d->longTicks = t/tickSec;
   }

// Rotate the next tick to the measured pitch and integrate coherently over
// lc ticks.  Returns the power, |sum|^2/lc.
static inline float32_t cwdPower(float32_t xi, float32_t xq, float32_t* rc, float32_t* rs,
         float32_t dc, float32_t ds, float32_t* bi, float32_t* bq, int lc, int* bix,
         float32_t* si, float32_t* sq, uint32_t n) {
   float32_t yi = xi*(*rc) - xq*(*rs);
   float32_t yq = xi*(*rs) + xq*(*rc);
   float32_t c = (*rc)*dc - (*rs)*ds;
   *rs = (*rc)*ds + (*rs)*dc;
   *rc = c;
   *si += yi - bi[*bix];
   *sq += yq - bq[*bix];
   bi[*bix] = yi;  bq[*bix] = yq;
   if(++(*bix) >= lc)  *bix = 0;
   if((n & 1023) == 0)            // Renormalize and re-sum now and then
      {
      float32_t g = 1.5f - 0.5f*((*rc)*(*rc) + (*rs)*(*rs));
      *rc *= g;  *rs *= g;
      *si = *sq = 0.0f;
      for(int k=0; k<lc; k++)  { *si += bi[k];  *sq += bq[k]; }
      }
   return ((*si)*(*si) + (*sq)*(*sq))/lc;
   }

// Starting levels for a stretch of the buffer: a histogram of the power
// (1 dB steps), split in two by k-means on amplitude.
void radioCWDemodulator_F32::detLevels(cwdDet* d, uint32_t t0, uint32_t t1) {
   static uint16_t hist[160];
   for(int i=0; i<160; i++)  hist[i] = 0;
   cwdDet c = *d;
   uint32_t n = 0, total = 0;
   for(uint32_t t=t0; t<t1; t++, n++)
      {
      float32_t p = cwdPower(ringI[t & (CWD_RING_TICKS-1)], ringQ[t & (CWD_RING_TICKS-1)],
                    &c.rc, &c.rs, c.dc, c.ds, c.bi, c.bq, c.lc, &c.bix, &c.si, &c.sq, n + 1);
      if(n < (uint32_t)c.lc || p < CWD_SILENT_P)  continue;
      int b = (int)(10.0f*log10f(p) + 140.0f);
      hist[constrain(b, 0, 159)]++;
      total++;
      }
   if(total < 20)  return;
   // Starting points, the 20th and 95th percentiles
   uint32_t acc = 0;  int b20 = 0, b95 = 159;
   for(int b=0; b<160; b++)
      {
      acc += hist[b];
      if(acc < total/5)  b20 = b;
      if(acc < (total*19)/20)  b95 = b;
      }
   float32_t amp[160];
   for(int b=0; b<160; b++)  amp[b] = powf(10.0f, 0.05f*(b + 0.5f - 140.0f));
   float32_t lo = amp[b20], hi = amp[b95];
   if(hi < 1.3f*lo)  hi = 1.3f*lo;
   for(int it=0; it<10; it++)
      {
      float32_t thr = 0.5f*(lo + hi), sl = 0, nl = 0, sh = 0, nh = 0;
      for(int b=0; b<160; b++)
         {
         if(!hist[b])  continue;
         if(amp[b] < thr)  { sl += hist[b]*amp[b]*amp[b];  nl += hist[b]; }
         else              { sh += hist[b]*amp[b]*amp[b];  nh += hist[b]; }
         }
      if(nl > 0)  lo = sqrtf(sl/nl);
      if(nh > 0)  hi = sqrtf(sh/nh);
      }
   d->pn = lo*lo;
   d->pm = hi*hi;
#ifdef CWD_DEBUG
   fprintf(stderr, "LEVELS t %.2f-%.2f  lc %d  total %lu  b20 %d b95 %d  pn %.3g pm %.3g (%.1f dB)\n",
           t0*tickSec, t1*tickSec, d->lc, (unsigned long)total, b20, b95, d->pn, d->pm, 10*log10f(d->pm/d->pn));
#endif
   if(d->pm < 1.5f*d->pn)  d->pm = 1.5f*d->pn;
   }

// One tick through the detector.  Returns 1 and fills out when a mark or
// a space has ended (or a long space is sent early as "open").
int radioCWDemodulator_F32::detTick(cwdDet* d, cwdElem* out) {
   uint32_t t = d->tick;
   float32_t p = cwdPower(ringI[t & (CWD_RING_TICKS-1)], ringQ[t & (CWD_RING_TICKS-1)],
                 &d->rc, &d->rs, d->dc, d->ds, d->bi, d->bq, d->lc, &d->bix,
                 &d->si, &d->sq, d->nTicks + 1);
   d->tick++;
   d->nTicks++;
   float32_t a = sqrtf(p);
   if(d->nTicks <= (uint32_t)d->lc)  { d->lastA = a;  return 0; }
   if(d->pn <= 0.0f)
      {
      if(p < CWD_SILENT_P)  { d->lastA = a;  return 0; }   // Wait for real input
      d->pn = p;  d->pm = 4.0f*d->pn;
      }
   float32_t am = sqrtf(d->pm), an = sqrtf(d->pn);
   // Threshold at the midpoint in dB (geometric mean): at low SNR this is
   // close to the linear midpoint; with a strong signal it sits well below
   // the mark level, so a fading mark is not lost.
   float32_t thr = sqrtf(am*an), hy = 0.2f*(thr - an);
   // Levels: the mark level from above the threshold, the space level
   // from below.  During a long silence the mark level slowly falls, so a
   // weaker station that follows can be seen.
   if(a > thr)  d->pm += (p - d->pm)*(1.0f/150.0f);
   else         d->pn += (p - d->pn)*(1.0f/500.0f);
   float32_t centre = (float32_t)t - 0.5f*(d->lc - 1);   // Time this output stands for
   if(!d->key && centre - d->runStart > 1.0f/tickSec)
      d->pm += (1.5f*d->pn - d->pm)*(1.0f/1500.0f);
   // Likewise during a key down too long to be Morse the space level slowly
   // rises, so the detector can't stay stuck key down if the noise came up
   // (more gain, or a space level learned from a quiet start).
   else if(d->key && centre - d->runStart > CWD_LONG_KEY/tickSec)
      d->pn += (p - d->pn)*(1.0f/500.0f);
   if(d->pm < 1.5f*d->pn)  d->pm = 1.5f*d->pn;

   if(d->key)  { d->sumP += p;  d->nP++; }
   int n = 0;
   // The edge time is where the amplitude crossed the midpoint (found by
   // interpolation); the hysteresis then confirms that it was an edge.
   if(!d->key)
      {
      if(d->lastA < thr && a >= thr)
         d->tCross = centre - 1.0f + (thr - d->lastA)/(a - d->lastA);
      else if(a < thr)
         d->tCross = -1.0f;
      }
   else
      {
      if(d->lastA > thr && a <= thr)
         d->tCross = centre - 1.0f + (d->lastA - thr)/(d->lastA - a);
      else if(a > thr)
         d->tCross = -1.0f;
      }
   if(!d->key && a > thr + hy)
      {
      float32_t tc = (d->tCross >= 0.0f) ? d->tCross : centre;
      if(!d->openSent)
         {
         out->dur = (tc - d->runStart)*tickSec;
         out->end = (uint32_t)tc;  out->mark = 0;  out->open = 0;  out->q = 0.0f;
         n = 1;
         }
      d->key = true;  d->runStart = tc;  d->openSent = false;
      d->sumP = p;  d->nP = 1;
      d->tCross = -1.0f;
      }
   else if(d->key && a < thr - hy)
      {
      float32_t tc = (d->tCross >= 0.0f) ? d->tCross : centre;
      out->dur = (tc - d->runStart)*tickSec;
      out->end = (uint32_t)tc;  out->mark = 1;  out->open = 0;
      // Quality: the mark's mean power between the space (0) and mark (1) levels
      out->q = (d->sumP/(d->nP ? d->nP : 1) - d->pn)/(d->pm - d->pn + 1e-30f);
      n = 1;
      d->key = false;  d->runStart = tc;
      d->marks++;
      d->tCross = -1.0f;
      }
   else if(!d->key && !d->openSent && centre - d->runStart > d->longTicks)
      {
      out->dur = d->longTicks*tickSec;
      out->end = (uint32_t)centre;  out->mark = 0;  out->open = 1;  out->q = 0.0f;
      d->openSent = true;
      n = 1;
      }
   d->lastA = a;
   return n;
   }

// Add a finished mark or space to the SNR measurement.  The levels pm and pn
// of the detector include the rise and fall of every element, which is right
// for its threshold, but makes the mark low and the space high.  Here the
// element is integrated again, using only windows that are all inside of it,
// clear of the keying and filter edges.  Elements too short for that are
// left out.
void radioCWDemodulator_F32::snrElem(const cwdElem& e) {
   const float32_t guard = 0.008f/tickSec;             // 8 ms at each end
   int32_t t1 = (int32_t)((float32_t)e.end - guard);
   int32_t t0 = (int32_t)((float32_t)e.end - e.dur/tickSec + guard) + 1;
   int32_t oldest = (int32_t)ringHead - (CWD_RING_TICKS - 100);
   if(t0 < 0)  t0 = 0;
   if(t0 < oldest)  t0 = oldest;
   if(t1 - t0 < det.lc)  return;
   float32_t bi[CWD_MAX_LC], bq[CWD_MAX_LC];
   for(int i=0; i<CWD_MAX_LC; i++)  bi[i] = bq[i] = 0.0f;
   float32_t rc = 1.0f, rs = 0.0f, si = 0.0f, sq = 0.0f, sum = 0.0f;
   int bix = 0, n = 0, count = 0;
   for(int32_t t=t0; t<t1; t++)
      {
      float32_t p = cwdPower(ringI[t & (CWD_RING_TICKS-1)], ringQ[t & (CWD_RING_TICKS-1)],
                    &rc, &rs, det.dc, det.ds, bi, bq, det.lc, &bix, &si, &sq, n + 1);
      if(++n >= det.lc)  { sum += p;  count++; }
      }
   // Averages over about the last 2 s inside of marks, and of spaces
   int k = e.mark ? 1 : 0;
   float32_t keep = expf(-count*tickSec/2.0f);
   snrSum[k] = keep*snrSum[k] + sum;
   snrN[k]   = keep*snrN[k] + count;
   }

// Key down SNR, dB in 2500 Hz
float32_t radioCWDemodulator_F32::snrNow(void) {
   float32_t pm = det.pm, pn = det.pn;                 // Until there is a measurement
   if(snrN[0] > 0.0f && snrN[1] > 0.0f)  { pm = snrSum[1]/snrN[1];  pn = snrSum[0]/snrN[0]; }
   // Noise gain from the 1 kHz samples to the integrated power.  The FIR
   // correlates the noise of nearby ticks, 2 samples apart.
   float32_t g = firG2;
   for(int k=1; k<det.lc && 2*k<CWD_FIR_TAPS; k++)
      {
      float32_t r = 0.0f;
      for(int n=0; n+2*k<CWD_FIR_TAPS; n++)  r += firH[n]*firH[n+2*k];
      g += 2.0f*r*(det.lc - k)/det.lc;
      }
   float32_t snr = (pm - pn)/(det.lc*(pn + 1e-30f))*g*(sampleRate_Hz/dec1)/2500.0f;
   if(snr < 1e-4f)  return -40.0f;
   if(snr > 1e6f)   return 60.0f;                      // No noise to speak of
   return 10.0f*log10f(snr);
   }

// Run a detector over the buffer.  No space is sent early as "open": the
// timing isn't known yet, so every space is kept at its full length.
int radioCWDemodulator_F32::runDet(cwdDet* d, uint32_t t0, uint32_t t1, cwdElem* el, int maxEl) {
   detLevels(d, t0, t1);
   d->longTicks = 1.0e9f;
   int n = 0;
   cwdElem e;
   while(d->tick < t1)
      if(detTick(d, &e) && n < maxEl)  el[n++] = e;
   return n;
   }

int radioCWDemodulator_F32::lcFor(float32_t dot) {
   int lc = (int)(0.5f*dot/tickSec + 0.5f);
   return constrain(lc, 2, CWD_MAX_LC);
   }

// ---------------- Spectrum ----------------
void radioCWDemodulator_F32::fft256(void) {
   const int N = CWD_FFT;
   for(int i=1, j=0; i<N; i++)
      {
      int bit = N >> 1;
      for(; j & bit; bit >>= 1)  j ^= bit;
      j ^= bit;
      if(i < j)
         {
         float32_t t = fftRe[i];  fftRe[i] = fftRe[j];  fftRe[j] = t;
         t = fftIm[i];  fftIm[i] = fftIm[j];  fftIm[j] = t;
         }
      }
   for(int len=2; len<=N; len<<=1)
      {
      int half = len >> 1, step = N/len;
      for(int i=0; i<N; i+=len)
         for(int j=0; j<half; j++)
            {
            float32_t wr = twC[j*step], wi = twS[j*step];
            int a = i + j, b = a + half;
            float32_t tr = wr*fftRe[b] - wi*fftIm[b];
            float32_t ti = wr*fftIm[b] + wi*fftRe[b];
            fftRe[b] = fftRe[a] - tr;  fftIm[b] = fftIm[a] - ti;
            fftRe[a] += tr;            fftIm[a] += ti;
            }
      }
   }

// Power spectrum of the 256 ticks before endTick.  Bin k is k*binHz for
// k < 128 and (k-256)*binHz above, relative to the set pitch.
void radioCWDemodulator_F32::spectrum(uint32_t endTick, float32_t* pw) {
   uint32_t t0 = endTick - CWD_FFT;
   for(int n=0; n<CWD_FFT; n++)
      {
      fftRe[n] = hann[n]*ringI[(t0 + n) & (CWD_RING_TICKS-1)];
      fftIm[n] = hann[n]*ringQ[(t0 + n) & (CWD_RING_TICKS-1)];
      }
   fft256();
   for(int k=0; k<CWD_FFT; k++)  pw[k] = fftRe[k]*fftRe[k] + fftIm[k]*fftIm[k];
   }

static float32_t cwdMedian(float32_t* a, int n) {   // Quickselect, changes a
   int lo = 0, hi = n - 1, k = n/2;
   while(lo < hi)
      {
      float32_t pv = a[(lo + hi)/2];
      int i = lo, j = hi;
      while(i <= j)
         {
         while(a[i] < pv)  i++;
         while(a[j] > pv)  j--;
         if(i <= j)  { float32_t t = a[i];  a[i] = a[j];  a[j] = t;  i++;  j--; }
         }
      if(k <= j)  hi = j;
      else if(k >= i)  lo = i;
      else  break;
      }
   return a[k];
   }

// The strongest bin within the search range, interpolated.  Returns its
// offset from the set pitch, Hz, and the peak over the median noise.
float32_t radioCWDemodulator_F32::findPeak(const float32_t* pw, float32_t* snr) {
   const float32_t binHz = 1.0f/(CWD_FFT*tickSec);
   int kmax = (int)(searchHz/binHz);
   int kn = (int)(200.0f/binHz);
   if(kn > CWD_FFT/2 - 2)  kn = CWD_FFT/2 - 2;
   int best = 0;  float32_t pk = -1.0f;
   for(int k=-kmax; k<=kmax; k++)
      {
      float32_t v = pw[k & (CWD_FFT-1)];
      if(v > pk)  { pk = v;  best = k; }
      }
   float32_t tmp[CWD_FFT];
   int m = 0;
   for(int k=-kn; k<=kn; k++)  tmp[m++] = pw[k & (CWD_FFT-1)];
   float32_t med = cwdMedian(tmp, m);
   float32_t a = 10.0f*log10f(pw[(best - 1) & (CWD_FFT-1)] + 1e-30f);
   float32_t b = 10.0f*log10f(pk + 1e-30f);
   float32_t c = 10.0f*log10f(pw[(best + 1) & (CWD_FFT-1)] + 1e-30f);
   float32_t den = a - 2.0f*b + c, delta = 0.0f;
   if(den < -1e-6f)  delta = constrain(0.5f*(a - c)/den, -0.5f, 0.5f);
   *snr = 10.0f*log10f((pk + 1e-30f)/(med + 1e-30f));
   return (best + delta)*binHz;
   }

// ---------------- Timing model ----------------
void radioCWDemodulator_F32::modelDefault(cwdModel* m, float32_t dot) {
   m->s = logf(dot);
   static const float32_t r0[CWD_NCLASS]  = {0.0f, 1.0986f, 0.0f, 0.0f, 1.0986f, 1.9459f};
   static const float32_t sg0[CWD_NCLASS] = {0.15f, 0.15f, 0.2f, 0.2f, 0.25f, 0.3f};
   for(int k=0; k<CWD_NCLASS; k++)  { m->r[k] = r0[k];  m->sig[k] = sg0[k]; }
   }

float32_t radioCWDemodulator_F32::clampS(float32_t s) {
   return constrain(s, logf(1.2f/maxWpm), logf(1.2f/minWpm));
   }

// Keep the classes apart, so learning can't run away (a class drifting
// into its neighbor and then taking its elements): dash at least 1.6 dots,
// character space at least 1.5 times the longer element space, word space
// at least 1.8 times the character space.
// setMinCharSpace() can raise the least character space.
void radioCWDemodulator_F32::modelOrder(cwdModel* m) {
   if(m->r[CWD_DASH] < 0.47f)  m->r[CWD_DASH] = 0.47f;
   float32_t e = (m->r[CWD_ESP_DOT] > m->r[CWD_ESP_DASH]) ? m->r[CWD_ESP_DOT] : m->r[CWD_ESP_DASH];
   if(m->r[CWD_CSP] < e + 0.4f)  m->r[CWD_CSP] = e + 0.4f;
   if(minCharSp > 0.0f && m->r[CWD_CSP] < logf(minCharSp))  m->r[CWD_CSP] = logf(minCharSp);
   if(m->r[CWD_WSP] < m->r[CWD_CSP] + 0.59f)  m->r[CWD_WSP] = m->r[CWD_CSP] + 0.59f;
   }

// Log likelihood of log duration x for a class.  A word space has no upper
// limit (any long gap is one) and long dashes are forgiven a little.
static inline float32_t cwdLL(const void* mp, int cls, float32_t x) {
   const float32_t* s = (const float32_t*)mp;          // s, r[6], sig[6]
   float32_t sig = s[1 + CWD_NCLASS + cls];
   float32_t z = (x - (s[0] + s[1 + cls]))/sig;
   if(cls == CWD_WSP && z > 0.0f)   z = 0.0f;
   if(cls == CWD_DASH && z > 0.0f)  z *= 0.5f;
   return -0.5f*z*z - logf(sig);
   }

float32_t radioCWDemodulator_F32::ll(int cls, float32_t x) { return cwdLL(&model, cls, x); }

// Learn from a decided element.  Speed (s) follows marks and element
// spaces quickly; the ratios follow slowly.  Character and word spaces
// change only their own ratios, so Farnsworth spacing doesn't move the
// speed.
void radioCWDemodulator_F32::modelUpdate(int cls, float32_t x) {
   if(!modelValid)  return;
   float32_t e = x - (model.s + model.r[cls]);
   if(fabsf(e) > 2.5f*model.sig[cls] && cls != CWD_WSP)  return;   // An outlier
   if(cls <= CWD_ESP_DASH)  model.s += 0.08f*adaptRate*e;
   static const float32_t ar[CWD_NCLASS] = {0.0f, 0.03f, 0.03f, 0.03f, 0.06f, 0.1f};
   model.r[cls] += adaptRate*ar[cls]*e;
   float32_t v = model.sig[cls]*model.sig[cls];
   v += 0.03f*adaptRate*(e*e - v);
   model.sig[cls] = constrain(sqrtf(v), 0.06f, 0.5f);
   model.s = clampS(model.s);
   modelOrder(&model);
   detSetLong(&det);
   }

// A first dot length from a set of elements: split the marks in two (in
// log length); if they don't split, the element spaces tell whether the
// marks are dots or dashes.
float32_t radioCWDemodulator_F32::dotFromElems(const cwdElem* el, int n, float32_t guess) {
   static float32_t xs[CWD_MAX_ELEM], ys[CWD_MAX_ELEM];
   int m = 0, q = 0;
   for(int i=0; i<n; i++)
      {
      if(el[i].open || el[i].dur <= 0.0f)  continue;
      if(el[i].mark)  { if(el[i].q >= 0.5f)  xs[m++] = logf(el[i].dur); }   // Not weak ones
      else if(el[i].dur < 3.0f && i > 0)  ys[q++] = logf(el[i].dur);
      }
   if(m < 2)  return guess;
   for(int i=1; i<m; i++)                    // Insertion sort
      { float32_t v = xs[i];  int j = i - 1;  while(j >= 0 && xs[j] > v) { xs[j+1] = xs[j];  j--; }  xs[j+1] = v; }
   float32_t tot = 0.0f;
   for(int i=0; i<m; i++)  tot += xs[i];
   // Best split in two, each side at least 15% of the marks
   int kmin = (m*15 + 99)/100;
   if(kmin < 1)  kmin = 1;
   float32_t bestV = -1.0f, mlo = tot/m, mhi = tot/m, s1 = 0.0f;
   int kBest = 0;
   for(int k=1; k<m; k++)
      {
      s1 += xs[k-1];
      if(k < kmin || m - k < kmin)  continue;
      float32_t m1 = s1/k, m2 = (tot - s1)/(m - k);
      float32_t v = (float32_t)k*(m - k)*(m2 - m1)*(m2 - m1);
      if(v > bestV)  { bestV = v;  mlo = m1;  mhi = m2;  kBest = k; }
      }
   float32_t dot;
   bool split = (kBest > 0 && mhi - mlo > 0.59f);       // ln 1.8
   if(split)
      dot = expf(mlo);
   else
      {
      float32_t mm = tot/m;
      dot = expf(mm);
      if(q > 2)
         {
         for(int i=1; i<q; i++)
            { float32_t v = ys[i];  int j = i - 1;  while(j >= 0 && ys[j] > v) { ys[j+1] = ys[j];  j--; }  ys[j+1] = v; }
         if(mm - ys[q/4] > 0.69f)  dot = expf(mm)/3.0f;   // Marks are dashes
         }
      }
   // Better: the period of a dot and the element space after it.  The
   // detector's edge bias lengthens one and shortens the other, so the sum
   // is close to two dots even when each is off.
   float32_t lim = 0.5f*(mlo + mhi);
   int np = 0;
   for(int i=0; i+1<n; i++)
      {
      if(!el[i].mark || el[i+1].mark || el[i].open || el[i+1].open || el[i].q < 0.5f)  continue;
      float32_t x = logf(el[i].dur > 0.001f ? el[i].dur : 0.001f);
      if(split && x > lim)  continue;                      // Dots only
      float32_t per = el[i].dur + el[i+1].dur;
      if(per < 1.3f*dot || per > 3.0f*dot)  continue;      // Not an element space
      ys[np++] = per;
      }
   if(np >= 4)
      {
      for(int i=1; i<np; i++)
         { float32_t v = ys[i];  int j = i - 1;  while(j >= 0 && ys[j] > v) { ys[j+1] = ys[j];  j--; }  ys[j+1] = v; }
      dot = 0.5f*ys[np/2];
      }
   return expf(clampS(logf(dot)));
   }

// Fit the timing model to a set of elements, MAP style: classify every
// element with the current model, re-estimate, repeat.  n0 is how many
// elements the prior is worth: small for a new station, larger for a
// remembered one.
void radioCWDemodulator_F32::fitModel(const cwdElem* el, int n, const cwdModel* prior, float32_t n0, cwdModel* out) {
   static int8_t cls[CWD_MAX_ELEM];
   cwdModel m = *prior;
   bool newStation = (n0 < 4.0f);
   int firstMark = 0;
   while(firstMark < n && !el[firstMark].mark)  firstMark++;
   if(newStation)
      {
      // Character and word spaces from the data: spaces clearly longer
      // than an element space, split in two if they split.
      static float32_t ys[CWD_MAX_ELEM];
      int q = 0;
      for(int i=firstMark; i<n; i++)
         if(!el[i].mark && !el[i].open && el[i].dur < 4.0f)
            {
            float32_t y = logf(el[i].dur);
            if(y > m.s + 0.53f)  ys[q++] = y;                // ln 1.7
            }
      if(q >= 1)
         {
         for(int i=1; i<q; i++)
            { float32_t v = ys[i];  int j = i - 1;  while(j >= 0 && ys[j] > v) { ys[j+1] = ys[j];  j--; }  ys[j+1] = v; }
         float32_t tot = 0.0f;
         for(int i=0; i<q; i++)  tot += ys[i];
         float32_t bestV = -1.0f, mlo = tot/q, mhi = tot/q, s1 = 0.0f;
         for(int k=1; k<q; k++)
            {
            s1 += ys[k-1];
            float32_t m1 = s1/k, m2 = (tot - s1)/(q - k);
            float32_t v = (float32_t)k*(q - k)*(m2 - m1)*(m2 - m1);
            if(v > bestV)  { bestV = v;  mlo = m1;  mhi = m2; }
            }
         if(mhi - mlo > 0.47f)                               // ln 1.6
            { m.r[CWD_CSP] = mlo - m.s;  m.r[CWD_WSP] = mhi - m.s; }
         else
            { m.r[CWD_CSP] = tot/q - m.s;  m.r[CWD_WSP] = m.r[CWD_CSP] + 0.85f; }
         if(m.r[CWD_WSP] < m.r[CWD_CSP] + 0.4f)  m.r[CWD_WSP] = m.r[CWD_CSP] + 0.4f;
         }
      }
#ifdef CWD_DEBUG
   fprintf(stderr, "FIT init: dot %.1f ms  csp %.2f  wsp %.2f dots (n0 %.0f, %d elements)\n",
           1000*expf(m.s), expf(m.r[CWD_CSP]), expf(m.r[CWD_WSP]), n0, n);
#endif
   if(minCharSp > 0.0f)  modelOrder(&m);
   cwdModel p0 = m;                 // The prior the fit is pulled toward
   float32_t n0s = newStation ? 0.0f : n0;
   for(int it=0; it<8; it++)
      {
      // Classify
      int prevMark = CWD_DOT;
      for(int i=0; i<n; i++)
         {
         cls[i] = -1;
         if(el[i].open || el[i].dur <= 0.0f || i < firstMark)  continue;
         float32_t x = logf(el[i].dur);
         if(el[i].mark)
            {
            cls[i] = (cwdLL(&m, CWD_DOT, x) >= cwdLL(&m, CWD_DASH, x)) ? CWD_DOT : CWD_DASH;
            prevMark = cls[i];
            }
         else if(el[i].dur < 4.0f)
            {
            int ce = (prevMark == CWD_DOT) ? CWD_ESP_DOT : CWD_ESP_DASH;
            float32_t le = cwdLL(&m, ce, x), lc = cwdLL(&m, CWD_CSP, x), lw = cwdLL(&m, CWD_WSP, x);
            cls[i] = (le >= lc && le >= lw) ? ce : (lc >= lw ? CWD_CSP : CWD_WSP);
            }
         }
      // Speed: from the marks and element spaces
      float32_t ss = n0s*p0.s, ns = n0s;
      for(int i=0; i<n; i++)
         if(cls[i] >= 0 && cls[i] <= CWD_ESP_DASH && !(el[i].mark && el[i].q < 0.5f))
            { ss += logf(el[i].dur) - m.r[cls[i]];  ns += 1.0f; }
      if(ns > 0.0f)  m.s = clampS(ss/ns);
      // Ratios and spreads
      for(int k=1; k<CWD_NCLASS; k++)
         {
         float32_t sr = n0*p0.r[k], nk = n0, sv = n0*p0.sig[k]*p0.sig[k];
         for(int i=0; i<n; i++)
            if(cls[i] == k)  { sr += logf(el[i].dur) - m.s;  nk += 1.0f; }
         if(nk > 0.0f)  m.r[k] = sr/nk;
         for(int i=0; i<n; i++)
            if(cls[i] == k)  { float32_t e = logf(el[i].dur) - m.s - m.r[k];  sv += e*e; }
         if(nk > 0.0f)  m.sig[k] = constrain(sqrtf(sv/nk), 0.06f, 0.5f);
         }
      float32_t sv = n0*p0.sig[0]*p0.sig[0], nk = n0;
      for(int i=0; i<n; i++)
         if(cls[i] == CWD_DOT)  { float32_t e = logf(el[i].dur) - m.s;  sv += e*e;  nk += 1.0f; }
      if(nk > 0.0f)  m.sig[0] = constrain(sqrtf(sv/nk), 0.06f, 0.5f);
      modelOrder(&m);
      }
#ifdef CWD_DEBUG
   fprintf(stderr, "FIT end:  dot %.1f ms  dash %.2f  esp %.2f/%.2f  csp %.2f  wsp %.2f dots\n",
           1000*expf(m.s), expf(m.r[1]), expf(m.r[2]), expf(m.r[3]), expf(m.r[4]), expf(m.r[5]));
#endif
   *out = m;
   }

// How well a model explains a set of elements: the mean log likelihood of
// each element in its best class.  Tight timing scores high.
float32_t radioCWDemodulator_F32::scoreModel(const cwdElem* el, int n, const cwdModel* m) {
   float32_t sum = 0.0f;  int cnt = 0, prevMark = CWD_DOT;
   bool started = false;
   for(int i=0; i<n; i++)
      {
      if(el[i].open || el[i].dur <= 0.0f)  continue;
      float32_t x = logf(el[i].dur);
      if(el[i].mark)
         {
         started = true;
         float32_t a = cwdLL(m, CWD_DOT, x), b = cwdLL(m, CWD_DASH, x);
         sum += (a > b) ? a : b;
         prevMark = (a > b) ? CWD_DOT : CWD_DASH;
         cnt++;
         }
      else if(started && el[i].dur < 4.0f)
         {
         float32_t a = cwdLL(m, prevMark == CWD_DOT ? CWD_ESP_DOT : CWD_ESP_DASH, x);
         float32_t b = cwdLL(m, CWD_CSP, x), c = cwdLL(m, CWD_WSP, x);
         float32_t v = (a > b) ? a : b;
         sum += (v > c) ? v : c;
         cnt++;
         }
      }
   return (cnt >= 8) ? sum/cnt : -1.0e30f;
   }

// Copy elements, joining a very short mark or space (under gmin seconds)
// with its neighbors.  Returns the number copied.
// A glitch: a mark or space much shorter than the shortest of its kind
// (gMark, gSpace, s), or a short weak mark (noise).
bool radioCWDemodulator_F32::isGlitch(const cwdElem& e, float32_t gMark, float32_t gSpace) {
   if(e.mark)  return e.dur < gMark || (e.q < 0.5f && e.dur < 2.0f*gMark);
   return e.dur < gSpace;
   }

int radioCWDemodulator_F32::cleanElems(const cwdElem* in, int n, cwdElem* out, float32_t gmin) {
   int nc = 0;
   for(int i=0; i<n; i++)
      {
      out[nc++] = in[i];
      if(nc >= 3 && isGlitch(out[nc-2], gmin, gmin) && out[nc-3].mark == out[nc-1].mark &&
         out[nc-3].mark != out[nc-2].mark && !out[nc-1].open && !out[nc-3].open)
         {
         out[nc-3].dur += out[nc-2].dur + out[nc-1].dur;
         out[nc-3].end = out[nc-1].end;
         nc -= 2;
         }
      }
   return nc;
   }

// ---------------- Glitch filter ----------------
// A mark or space much shorter than a dot, between two of the other kind,
// is noise or a dropout: the three become one.
void radioCWDemodulator_F32::elemIn(const cwdElem& e) {
#ifdef CWD_DEBUG
   fprintf(stderr, "EL %8.3f %s %6.1f ms  q %5.2f  %s\n", e.end*tickSec, e.mark ? "M" : "s",
           1000.0f*e.dur, e.q, e.open ? "open" : "");
#endif
   if(gqn >= 4)  { viterbiStep(gq[0]);  for(int i=1; i<gqn; i++) gq[i-1] = gq[i];  gqn--; }
   gq[gqn++] = e;
   float32_t gMark = 0.35f*expf(model.s + model.r[CWD_DOT]);
   float32_t gSpace = 0.35f*expf(model.s + (model.r[CWD_ESP_DOT] < model.r[CWD_ESP_DASH] ?
                      model.r[CWD_ESP_DOT] : model.r[CWD_ESP_DASH]));
   while(gqn >= 3)
      {
      if(isGlitch(gq[1], gMark, gSpace) && !gq[1].open && !gq[0].open && !gq[2].open &&
         gq[0].mark == gq[2].mark && gq[0].mark != gq[1].mark)
         {
         gq[0].dur += gq[1].dur + gq[2].dur;
         gq[0].end = gq[2].end;
         for(int i=3; i<gqn; i++)  gq[i-2] = gq[i];
         gqn -= 2;
         continue;
         }
      viterbiStep(gq[0]);
      for(int i=1; i<gqn; i++)  gq[i-1] = gq[i];
      gqn--;
      }
   if(e.open)  glitchFlush();
   }

void radioCWDemodulator_F32::glitchFlush(void) {
   for(int i=0; i<gqn; i++)  viterbiStep(gq[i]);
   gqn = 0;
   commit(true);
   }

// ---------------- Viterbi decoder ----------------
void radioCWDemodulator_F32::viterbiReset(void) {
   for(int s=0; s<CWD_MAX_NODES; s++)  V[s] = CWD_DEAD;
   V[CWD_ROOTW] = 0.0f;
   stepCount = commitCount = 0;
   lastState = CWD_ROOTW;
   }

void radioCWDemodulator_F32::viterbiStep(const cwdElem& e) {
   uint32_t k = stepCount & (CWD_STEPS - 1);
   stepEl[k] = e;
   for(int s=0; s<nNodes; s++)  Vn[s] = CWD_DEAD;
   float32_t x = logf(e.dur > 0.001f ? e.dur : 0.001f);
   if(e.mark)
      {
      float32_t l[2] = {ll(CWD_DOT, x), ll(CWD_DASH, x)};
      for(int s=0; s<nNodes; s++)
         {
         if(V[s] <= CWD_DEAD)  continue;
         for(int b=0; b<2; b++)
            {
            int c = nodes[s].child[b];
            float32_t v = V[s] + l[b];
            if(v > Vn[c])  { Vn[c] = v;  bp[k][c] = (uint8_t)s; }
            }
         }
      }
   else
      {
      float32_t le[2], lc, lw = ll(CWD_WSP, x);
      if(e.open)  { le[0] = le[1] = lc = CWD_DEAD; }
      else  { le[0] = ll(CWD_ESP_DOT, x);  le[1] = ll(CWD_ESP_DASH, x);  lc = ll(CWD_CSP, x); }
      for(int s=0; s<nNodes; s++)
         {
         if(V[s] <= CWD_DEAD)  continue;
         if(s < 2)                                  // A gap at a word start
            {
            if(V[s] > Vn[CWD_ROOTW])  { Vn[CWD_ROOTW] = V[s];  bp[k][CWD_ROOTW] = (uint8_t)s; }
            continue;
            }
         float32_t v = V[s] + le[nodes[s].last];  // Element space: same character
         if(v > Vn[s])  { Vn[s] = v;  bp[k][s] = (uint8_t)s; }
         int tok = nodes[s].tok;
         float32_t tp = (tok >= 0) ? langWeight*tokLogP[tok] : CWD_UNKNOWN_LOGP;
         v = V[s] + lc + tp;
         if(v > Vn[CWD_ROOTC])  { Vn[CWD_ROOTC] = v;  bp[k][CWD_ROOTC] = (uint8_t)s; }
         v = V[s] + lw + tp;
         if(v > Vn[CWD_ROOTW])  { Vn[CWD_ROOTW] = v;  bp[k][CWD_ROOTW] = (uint8_t)s; }
         }
      }
   float32_t mx = CWD_DEAD;
   for(int s=0; s<nNodes; s++)  if(Vn[s] > mx)  mx = Vn[s];
   for(int s=0; s<nNodes; s++)  V[s] = (Vn[s] > CWD_DEAD) ? Vn[s] - mx : CWD_DEAD;
   stepCount++;
   commit(false);
   }

// Decide the elements older than the latency (or all of them), along the
// best path, put out their characters and learn from them.
void radioCWDemodulator_F32::commit(bool all) {
   if(stepCount == commitCount)  { if(all) viterbiReset();  return; }
   uint32_t last = stepCount - 1;
   int32_t target;
   if(all)
      target = (int32_t)last;
   else
      {
      float32_t lat = latencySec/tickSec;
      uint32_t endLast = stepEl[last & (CWD_STEPS-1)].end;
      target = (int32_t)commitCount - 1;
      for(uint32_t j=commitCount; j + 3 <= last; j++)
         {
         if((float32_t)stepEl[j & (CWD_STEPS-1)].end + lat <= (float32_t)endLast)  target = (int32_t)j;
         else  break;
         }
      if(stepCount - commitCount > CWD_STEPS - 8)
         {
         int32_t f = (int32_t)(stepCount - (CWD_STEPS - 16));
         if(f > target)  target = f;
         }
      if(target < (int32_t)commitCount)  return;
      }
   int best = 0;
   for(int s=1; s<nNodes; s++)  if(V[s] > V[best])  best = s;
   int st = best;
   for(int32_t j=(int32_t)last; j>=(int32_t)commitCount; j--)
      {
      path[j & (CWD_STEPS-1)] = (uint8_t)st;
      st = bp[j & (CWD_STEPS-1)][st];
      }
   int prev = st;
   int J = nNodes - 1;
   for(int32_t j=(int32_t)commitCount; j<=target; j++)
      {
      int cur = path[j & (CWD_STEPS-1)];
      const cwdElem& e = stepEl[j & (CWD_STEPS-1)];
      float32_t x = logf(e.dur > 0.001f ? e.dur : 0.001f);
      if(e.mark)
         {
         if(cur != J && e.q >= 0.6f)  modelUpdate(nodes[prev].child[1] == cur ? CWD_DASH : CWD_DOT, x);
         }
      else if(prev >= 2)
         {
         if(cur == prev)
            { if(prev != J)  modelUpdate(nodes[prev].last ? CWD_ESP_DASH : CWD_ESP_DOT, x); }
         else
            {
            emitToken(nodes[prev].tok);
            if(cur == CWD_ROOTW)  putChars(" ");
            if(!e.open && prev != J)  modelUpdate(cur == CWD_ROOTC ? CWD_CSP : CWD_WSP, x);
            }
         }
      prev = cur;
      }
   commitCount = (uint32_t)target + 1;
   lastState = (uint8_t)prev;
   if(all)
      {
      if(prev >= 2)  emitToken(nodes[prev].tok);     // Ended inside a character
      viterbiReset();
      }
   }

void radioCWDemodulator_F32::putChars(const char* s) {
   for(; *s; s++)
      {
      if(*s == ' ')
         {
         if(lastWasSpace)  continue;
         lastWasSpace = true;
         }
      else
         lastWasSpace = false;
      uint16_t h = outHead, nx = (h + 1) & (CWD_OUT_SIZE - 1);
      if(nx == outTail)  return;                   // Full
      outBuf[h] = *s;
      outHead = nx;
      }
   }

void radioCWDemodulator_F32::emitToken(int tok) {
   nChars++;
   if(tok < 0)  { putChars("*");  return; }
   const char* s = tokStr[tok];
   if(prosignChars && s[0] == '<')
      {
      static const char* ps[] = {"<AR>+", "<BT>=", "<KN>(", "<AS>&", "<SK>%", "<HH>#"};
      for(int i=0; i<6; i++)
         if(!strncmp(s, ps[i], 4))  { char c[2] = {ps[i][4], 0};  putChars(c);  return; }
      }
   putChars(s);
   }

// ---------------- Stations ----------------
int radioCWDemodulator_F32::matchProfile(float32_t df) {
   int best = -1;  float32_t bd = 8.0f;
   for(int p=0; p<CWD_PROFILES; p++)
      if(prof[p].valid && fabsf(prof[p].df - df) < bd)  { bd = fabsf(prof[p].df - df);  best = p; }
   return best;
   }

void radioCWDemodulator_F32::saveProfile(void) {
   if(!modelValid)  return;
   int p = matchProfile(det.df);
   if(p < 0)
      {
      uint32_t oldest = 0xFFFFFFFF;
      for(int i=0; i<CWD_PROFILES; i++)
         {
         if(!prof[i].valid)  { p = i;  break; }
         if(prof[i].used < oldest)  { oldest = prof[i].used;  p = i; }
         }
      }
   prof[p].valid = true;
   prof[p].df = det.df;
   prof[p].m = model;
   prof[p].used = ++useCounter;
   curProf = p;
   }

// The end of a transmission (a long silence, a jump in pitch or the
// squelch closing): finish the text, remember the station, and get ready
// for the next one.
void radioCWDemodulator_F32::overEnded(void) {
   glitchFlush();
   saveProfile();
   state = CWD_STATE_ACQUIRE;
   acqStart = ticksBack((uint32_t)(0.3f/tickSec));
   acqStartTick = procTick;
   acqMarkBase = det.marks;
   fastTried = false;
   }

// Find a station in the tick buffer from acqStart to now: its pitch, then
// its speed (choosing the integration to suit), then its timing; then
// decode the buffer and start tracking.  fast: only if it is a remembered
// station that fits.
bool radioCWDemodulator_F32::acquire(bool fast) {
   static cwdElem el[CWD_MAX_ELEM];
   static float32_t pacc[CWD_FFT];
   uint32_t t1 = procTick;
   uint32_t oldest = (ringHead > CWD_RING_TICKS - 512) ? ringHead - (CWD_RING_TICKS - 512) : 0;
   uint32_t t0 = acqStart;
   if(t0 < oldest)  t0 = oldest;
   if(t0 + CWD_FFT + 64 > t1)  return false;

   // Pitch, from the average spectrum of the stretch
   for(int k=0; k<CWD_FFT; k++)  pacc[k] = 0.0f;
   static float32_t pw[CWD_FFT];
   for(uint32_t t=t0 + CWD_FFT; t<=t1; t+=CWD_FFT/2)
      {
      spectrum(t, pw);
      for(int k=0; k<CWD_FFT; k++)  pacc[k] += pw[k];
      }
   float32_t snr;
   float32_t df = findPeak(pacc, &snr);
   int p = matchProfile(df);
   if(fast && p < 0)  return false;

   cwdModel prior, saved = model;
   float32_t dot0;
   if(p >= 0)  { prior = prof[p].m;  dot0 = expf(prior.s); }
   else        dot0 = modelValid ? dotSec() : 1.2f/20.0f;

   uint32_t w0 = (t0 > oldest + CWD_MAX_LC) ? t0 - CWD_MAX_LC : t0;
   static cwdElem ec[CWD_MAX_ELEM];
   cwdDet d;
   int n, nc;
   if(p < 0)
      {
      // Speed: try a range of integration lengths.  Each gives marks and
      // spaces, a dot length, and a timing model fitted to them.  Keep the
      // one whose integration suits its own dot length and whose elements
      // fit the model best.  Noise gives widely spread lengths that fit
      // poorly; the real signal gives tight groups.
      static const uint8_t lcs[] = {3, 4, 5, 7, 9, 12, 16, 21, 28, 36, 40};
      float32_t bestScore = -1.0e30f, bestDot = dot0;
      for(unsigned i=0; i<sizeof(lcs); i++)
         {
         detInit(&d, df, lcs[i], w0);
         n = runDet(&d, w0, t1, el, CWD_MAX_ELEM);
         float32_t dt = dotFromElems(el, n, dot0);
         nc = cleanElems(el, n, ec, 0.3f*dt);
         dt = dotFromElems(ec, nc, dt);
         int lcd = lcFor(dt);
         if(5*lcd < 2*lcs[i] || 2*lcd > 5*lcs[i])  continue;     // Doesn't suit
         cwdModel pr, fm;
         modelDefault(&pr, dt);
         fitModel(ec, nc, &pr, 1.0f, &fm);
         // The fit, plus the contrast at this integration: the right
         // setting both fits Morse timing and sees the tone most clearly.
         float32_t con = 10.0f*log10f(d.pm/(d.pn + 1e-30f) - 1.0f + 1e-6f);
         float32_t sc = scoreModel(ec, nc, &fm) + 0.15f*con;
#ifdef CWD_DEBUG
         fprintf(stderr, "SPEED lc %2d  dot %5.1f ms (%4.1f WPM)  lc for it %2d  elements %3d  score %.3f\n",
                 lcs[i], 1000.0f*dt, 1.2f/dt, lcd, nc, sc);
#endif
         if(sc > bestScore)  { bestScore = sc;  bestDot = dt; }
         }
      dot0 = bestDot;
      }
   detInit(&d, df, lcFor(dot0), w0);
   n = runDet(&d, w0, t1, el, CWD_MAX_ELEM);
   // Detection theory: below about 6 dB in the detection bandwidth the
   // copy would be mostly noise.  Wait for a better signal instead.
   float32_t inBand = 10.0f*log10f(d.pm/(d.pn + 1e-30f) - 1.0f + 1e-6f);
#ifdef CWD_DEBUG
   fprintf(stderr, "ACQ t %.2f  lc %d  dot %.1f ms  in-band SNR %.1f dB  spectrum peak %.1f dB  prof %d\n",
           t1*tickSec, d.lc, 1000.0f*dot0, inBand, snr, p);
#endif
   // Two tests: the tone stands out in the averaged spectrum (noise alone
   // gives about 2 to 3 dB), and the mark/space contrast (noise alone reads
   // about 6 dB on this measure, so 8.5 is about 8 dB of real SNR).
   if(inBand < minInBand_dB || snr < 5.0f)  return false;

   if(fast)
      {
      // Accept a remembered station only if its marks fit
      float32_t zs = 0.0f;  int nm = 0;
      for(int i=0; i<n; i++)
         if(el[i].mark)
            {
            float32_t x = logf(el[i].dur > 0.001f ? el[i].dur : 0.001f);
            float32_t z1 = fabsf(x - prior.s)/prior.sig[CWD_DOT];
            float32_t z2 = fabsf(x - prior.s - prior.r[CWD_DASH])/prior.sig[CWD_DASH];
            zs += (z1 < z2) ? z1 : z2;
            nm++;
            }
      if(nm < 4 || zs/nm > 1.5f)  return false;
      }

   nc = cleanElems(el, n, ec, 0.3f*dot0);
   if(p >= 0)
      fitModel(ec, nc, &prior, 8.0f, &model);
   else
      {
      modelDefault(&prior, dotFromElems(ec, nc, dot0));
      fitModel(ec, nc, &prior, 1.0f, &model);
      }
   (void)saved;
   modelValid = true;
   curProf = p;
   det = d;
   detSetLong(&det);

   // Decode the stretch with the new timing
   viterbiReset();
   gqn = 0;
   snrSum[0] = snrSum[1] = snrN[0] = snrN[1] = 0.0f;
   for(int i=0; i<n; i++)  { snrElem(el[i]);  elemIn(el[i]); }
   state = CWD_STATE_TRACK;
   nAcq++;
   jumpCount = 0;
   return true;
   }

// ---------------- service(): everything after update() ----------------
void radioCWDemodulator_F32::service(void) {
   uint32_t head = ringHead;
   if(head - procTick > CWD_RING_TICKS - 600)          // Fell too far behind
      {
      uint32_t keep = head - 1000;
      resetService();
      procTick = keep;
      nextFFT = procTick + CWD_FFT;
      detInit(&det, 0.0f, 6, procTick);
      }
   const uint32_t sec = (uint32_t)(1.0f/tickSec);
   while(procTick < head)
      {
      if(procTick >= nextFFT)
         {
         static float32_t pw[CWD_FFT];
         spectrum(procTick, pw);
         // A running mean for the first frames, then exponential
         if(!pAvgInit)  { nFrames = 0;  pAvgInit = true; }
         if(nFrames < 1000)  nFrames++;
         float32_t alpha = (nFrames < 5) ? 1.0f/nFrames : 0.2f;
         for(int k=0; k<CWD_FFT; k++)  pAvg[k] += alpha*(pw[k] - pAvg[k]);
         peakDf = findPeak(pAvg, &peakdB);
         bool was = sqOpen;
         if(squelch_dB <= 0.0f)  sqOpen = true;
         else if(nFrames < 4)  sqOpen = false;
         else if(peakdB >= squelch_dB)  sqOpen = true;
         else if(peakdB < squelch_dB - 1.5f)  sqOpen = false;
         if(was && !sqOpen)  sqClosedTick = procTick;
         // Follow the pitch while tracking; a jump means another station
         if(state == CWD_STATE_TRACK && sqOpen)
            {
            float32_t diff = peakDf - det.df;
            if(fabsf(diff) < 12.0f)
               {
               det.df += 0.1f*diff;
               float32_t w = 2.0f*PI*det.df*tickSec;
               det.dc = cosf(w);  det.ds = -sinf(w);
               jumpCount = 0;
               }
            else if(peakdB > squelch_dB + 3.0f && ++jumpCount >= 4)
               {
               overEnded();
               acqStart = ticksBack(2*sec);
               jumpCount = 0;
               }
            }
         nextFFT += CWD_FFT/2;
         }

      cwdElem e;
      int n = detTick(&det, &e);
      procTick++;
      bool sqLong = !sqOpen && (procTick - sqClosedTick > 3*sec);

      switch(state)
         {
         case CWD_STATE_SEARCH:
            if(sqOpen)
               {
               state = CWD_STATE_ACQUIRE;
               acqStart = ticksBack(3*sec);
               acqStartTick = procTick;
               acqMarkBase = det.marks;
               fastTried = false;
               }
            break;
         case CWD_STATE_ACQUIRE:
            {
            uint32_t marks = det.marks - acqMarkBase;
            float32_t el = (procTick - acqStartTick)*tickSec;
            if(sqLong)
               state = CWD_STATE_SEARCH;
            else if((marks >= acqMarks && el >= acqMinSec) || (el >= acqMaxSec && marks >= 4))
               {
               if(!acquire(false))  acqStartTick = procTick;
               }
            else if(!fastTried && marks >= 6)
               {
               fastTried = true;
               bool anyProf = false;
               for(int i=0; i<CWD_PROFILES; i++)  if(prof[i].valid)  anyProf = true;
               if(anyProf)  acquire(true);
               }
            }
            break;
         case CWD_STATE_TRACK:
            {
            if(n)  { snrElem(e);  elemIn(e); }
            float32_t w = expf(model.s + model.r[CWD_WSP]);
            float32_t gap = (newGapSec > 2.5f*w) ? newGapSec : 2.5f*w;
            if(!det.key && det.openSent &&
               ((float32_t)procTick - det.runStart)*tickSec > gap)
               overEnded();
            else if(sqLong)
               { overEnded();  state = CWD_STATE_SEARCH; }
            }
            break;
         }
      }
   }

// ---------------- Output and status ----------------
int radioCWDemodulator_F32::available(void) {
   service();
   return (outHead - outTail) & (CWD_OUT_SIZE - 1);
   }

int radioCWDemodulator_F32::read(void) {
   if(outHead == outTail)  return -1;
   char c = outBuf[outTail];
   outTail = (outTail + 1) & (CWD_OUT_SIZE - 1);
   return (uint8_t)c;
   }

void radioCWDemodulator_F32::getStatus(cwStatus* s) {
   service();
   s->state = state;
   s->squelchOpen = sqOpen;
   s->pitch_Hz = pitch + ((state == CWD_STATE_TRACK) ? det.df : peakDf);
   s->peak_dB = peakdB;
   s->snr_dB = snrNow();
   float32_t L[CWD_NCLASS];
   for(int k=0; k<CWD_NCLASS; k++)  L[k] = expf(model.s + model.r[k]);
   // The dot unit is half the dot period (dot + the space after it), which
   // the sender's weight doesn't change
   float32_t dot = 0.5f*(L[CWD_DOT] + L[CWD_ESP_DOT]);
   s->wpm = 1.2f/dot;
   s->weight = L[CWD_DOT]/dot;
   s->effWpm = 60.0f/(10.0f*L[CWD_DOT] + 4.0f*L[CWD_DASH] + 6.0f*L[CWD_ESP_DOT] +
                      3.0f*L[CWD_ESP_DASH] + 4.0f*L[CWD_CSP] + L[CWD_WSP]);
   s->dashDot = L[CWD_DASH]/L[CWD_DOT];
   s->elemSpaceDot = L[CWD_ESP_DOT]/dot;
   s->elemSpaceDash = L[CWD_ESP_DASH]/dot;
   s->charSpace = L[CWD_CSP]/dot;
   s->wordSpace = L[CWD_WSP]/dot;
   s->markSpread = 50.0f*(model.sig[CWD_DOT] + model.sig[CWD_DASH]);
   s->spaceSpread = 50.0f*(model.sig[CWD_ESP_DOT] + model.sig[CWD_ESP_DASH]);
   s->chars = nChars;
   s->acquisitions = nAcq;
   s->profile = curProf;
   s->lcTicks = (uint16_t)det.lc;
   }

void radioCWDemodulator_F32::printStatus(void) {
   cwStatus s;
   getStatus(&s);
   static const char* st[] = {"search", "acquire", "track"};
   Serial.print("CW ");             Serial.print(st[s.state]);
   Serial.print("  pitch ");        Serial.print(s.pitch_Hz, 1);
   Serial.print(" Hz  peak ");      Serial.print(s.peak_dB, 1);
   Serial.print(" dB  SNR ");       Serial.print(s.snr_dB, 1);
   Serial.print(" dB  ");           Serial.print(s.wpm, 1);
   Serial.print(" WPM (eff ");      Serial.print(s.effWpm, 1);
   Serial.println(")");
   Serial.print("   weight ");      Serial.print(s.weight, 2);
   Serial.print("  dash/dot ");     Serial.print(s.dashDot, 2);
   Serial.print("  elem sp ");      Serial.print(s.elemSpaceDot, 2);
   Serial.print("/");               Serial.print(s.elemSpaceDash, 2);
   Serial.print("  char sp ");      Serial.print(s.charSpace, 2);
   Serial.print("  word sp ");      Serial.print(s.wordSpace, 2);
   Serial.print("  spread ");       Serial.print(s.markSpread, 0);
   Serial.print("/");               Serial.print(s.spaceSpread, 0);
   Serial.print("%  chars ");       Serial.print(s.chars);
   Serial.print("  acq ");          Serial.println(s.acquisitions);
   }
