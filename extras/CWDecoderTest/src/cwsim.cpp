// cwsim.cpp  CW decoder test harness: Morse "fist" and channel simulator.
// MIT License.  Copyright (c) 2026 Bob Larkin.
//
// Makes a WAV file of Morse code from text, with a sending "fist" (speed,
// dash/dot ratio, weight, spacing, timing jitter, speed wander, bug keying)
// and a channel (pitch, pitch drift, SNR, key-click rise time, Rayleigh
// fading, slow QSB, impulse noise, an interfering station).  Also writes
// the truth text for scoring, and optionally every element's timing.
//
// SNR is the key-down signal power over the noise power in 2500 Hz, as
// WSJT-X and q65sim define it.  The noise is Gaussian and white to fs/2.
//
// Run with no arguments for the options.

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cmath>
#include <string>
#include <vector>
#include <random>
#include <fstream>
#include <sstream>
#include "morse.h"
#include "wav.h"

struct Fist {
   double wpm = 20.0;     // Speed, PARIS words per minute (dot = 1.2/wpm s)
   double dash = 3.0;     // Dash length, dots
   double weight = 0.0;   // Dots added to every mark and taken from the next space
   double ecs = 1.0;      // Space between elements of a character, dots
   double ccs = 3.0;      // Space between characters, dots
   double cws = 7.0;      // Space between words, dots
   double jitter = 0.0;   // Mark length spread: sd of the natural log
   double sjitter = -1.0; // Space length spread, -1 is the same as jitter
   double sdrift = 0.0;   // Speed wander: sd of the natural log, 10 s time constant
   double bug = 0.0;      // 1: dots and the spaces after them are machine timed
   };

struct Chan {
   double pitch = 600.0;  // Hz
   double pdrift = 0.0;   // Hz per minute
   double snr = 99.0;     // dB in 2500 Hz.  90 or more and no noise is added
   double rise = 5.0;     // ms, 10% to 90% about, raised cosine
   double fade = 0.0;     // Rayleigh fading Doppler spread, Hz (0 is off)
   double qsbp = 0.0;     // Slow QSB period, s (0 is off)
   double qsbd = 0.0;     // Slow QSB depth, dB peak to peak
   };

struct Segment {
   Fist f;
   Chan c;
   double gap = 1.0;      // Silence before this segment, s (not the first)
   std::string text;
   };

struct Element {
   int seg;
   bool mark;
   int kind;              // Mark: 0 dot, 1 dash.  Space: 0 element, 1 char, 2 word
   double t0, t1;
   double nominal;        // Length in dots before jitter and drift
   std::string tok;
   };

static std::mt19937_64 rng(1);
static double gauss() { static std::normal_distribution<double> n(0.0, 1.0); return n(rng); }
static double unif()  { return std::uniform_real_distribution<double>(0.0, 1.0)(rng); }

static bool setParam(Segment& s, const std::string& k, const std::string& v) {
   double x = atof(v.c_str());
   if(k == "wpm")          s.f.wpm = x;
   else if(k == "dash")    s.f.dash = x;
   else if(k == "weight")  s.f.weight = x;
   else if(k == "ecs")     s.f.ecs = x;
   else if(k == "ccs")     s.f.ccs = x;
   else if(k == "cws")     s.f.cws = x;
   else if(k == "jitter")  s.f.jitter = x;
   else if(k == "sjitter") s.f.sjitter = x;
   else if(k == "sdrift")  s.f.sdrift = x;
   else if(k == "bug")     s.f.bug = x;
   else if(k == "pitch")   s.c.pitch = x;
   else if(k == "pdrift")  s.c.pdrift = x;
   else if(k == "snr")     s.c.snr = x;
   else if(k == "rise")    s.c.rise = x;
   else if(k == "fade")    s.c.fade = x;
   else if(k == "qsbp")    s.c.qsbp = x;
   else if(k == "qsbd")    s.c.qsbd = x;
   else if(k == "gap")     s.gap = x;
   else return false;
   return true;
   }

static std::string randomGroups(int n) {
   static const char cs[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789";
   std::string s;
   for(int g=0; g<n; g++)
      {
      if(g)  s += ' ';
      for(int i=0; i<5; i++)  s += cs[(int)(unif()*36.0) % 36];
      }
   return s;
   }

// Key the text of one segment, starting at time t.  Returns the end time.
static double keySegment(const Segment& s, int segIdx, double t, std::vector<Element>& el) {
   const Fist& f = s.f;
   double dot = 1.2/f.wpm;
   double sj = (f.sjitter < 0.0) ? f.jitter : f.sjitter;
   double logSpeed = 0.0;
   const double tau = 10.0;
   double lastDur = 0.0;
   auto add = [&](bool mark, int kind, double nominal, double jit, const std::string& tok) {
      if(f.sdrift > 0.0 && lastDur > 0.0)
         logSpeed += -logSpeed*lastDur/tau + f.sdrift*sqrt(2.0*lastDur/tau)*gauss();
      double u = nominal;
      if(jit > 0.0)  u *= exp(jit*gauss());
      if(u < 0.1)  u = 0.1;
      double d = u*dot/exp(logSpeed);
      el.push_back({segIdx, mark, kind, t, t + d, nominal, tok});
      t += d;
      lastDur = d;
      };

   std::vector<std::string> toks = morseTokenize(s.text);
   bool first = true, word = false;
   for(auto& tok : toks)
      {
      if(tok == " ")  { word = true;  continue; }
      const char* code = morseCodeOf(tok);
      if(!code)
         { fprintf(stderr, "cwsim: no Morse for '%s', skipped\n", tok.c_str());  continue; }
      if(!first)
         add(false, word ? 2 : 1, (word ? f.cws : f.ccs) - f.weight, sj, "");
      first = false;
      word = false;
      for(int i=0; code[i]; i++)
         {
         bool isDot = (code[i] == '.');
         bool exact = (f.bug > 0.0) && isDot;
         add(true, isDot ? 0 : 1, (isDot ? 1.0 : f.dash) + f.weight, exact ? 0.0 : f.jitter, tok);
         if(code[i+1])
            add(false, 0, f.ecs - f.weight, exact ? 0.0 : sj, "");
         }
      }
   return t;
   }

static void usage(void) {
   fprintf(stderr,
"cwsim: Morse fist and channel simulator for CW decoder tests\n"
"  cwsim [options] -o out.wav [-truth truth.txt] [-elem elements.csv]\n"
"Text, one of:\n"
"  -t \"TEXT\"        Text to send.  Prosigns as <AR> <SK> <BT> <KN> ...\n"
"  -f file          Text from a file\n"
"  -groups N        N random 5 character groups (letters and figures)\n"
"  -script file     One segment per line:  key=value ... | TEXT\n"
"                   Values on a line override the command line ones.\n"
"                   Use it for a QSO, a change of station, etc.\n"
"Fist (also script keys, without the -):\n"
"  -wpm 20          Speed, PARIS words per minute\n"
"  -dash 3          Dash length, dots\n"
"  -weight 0        Dots added to marks, taken from spaces (+ heavy, - light)\n"
"  -ecs 1 -ccs 3 -cws 7   Element, character and word spaces, dots\n"
"  -jitter 0        Mark timing spread, sd of ln(length), e.g. 0.1 = 10%%\n"
"  -sjitter -1      Space timing spread, -1 is the same as jitter\n"
"  -sdrift 0        Speed wander, sd of ln(speed), 10 s time constant\n"
"  -bug 0           1 = bug: dots and the spaces after them are exact\n"
"Channel (also script keys):\n"
"  -pitch 600       Hz             -pdrift 0   Hz per minute\n"
"  -snr 99          dB in 2500 Hz, key down.  90 or more: no noise\n"
"  -rise 5          Key click shaping, ms\n"
"  -fade 0          Rayleigh fading, Doppler spread Hz (try 0.2 to 5)\n"
"  -qsbp 0 -qsbd 0  Slow QSB period s, depth dB peak to peak\n"
"  -gap 1           Script only: silence before this segment, s\n"
"Whole file:\n"
"  -fs 12000        Sample rate, Hz\n"
"  -seed 1          Random seed\n"
"  -lead 1          Noise before the first and after the last segment, s\n"
"  -qrm off,snr,wpm Interfering station: offset Hz from the first pitch,\n"
"                   its SNR dB and speed, sending random groups\n"
"  -qrn rate,amp    Impulse noise: impulses per second, peak in noise sd\n");
   exit(1);
   }

int main(int argc, char** argv) {
   Segment def;
   std::vector<Segment> segs;
   std::string outWav, truthFile, elemFile, scriptFile, textFile, text;
   int fs = 12000, groups = 0;
   unsigned long seed = 1;
   double lead = 1.0;
   double qrmOff = 0.0, qrmSnr = 0.0, qrmWpm = 0.0;  bool qrm = false;
   double qrnRate = 0.0, qrnAmp = 0.0;

   if(argc < 2)  usage();
   for(int i=1; i<argc; i++)
      {
      std::string a = argv[i];
      if(a[0] != '-' || i + 1 >= argc)  { fprintf(stderr, "cwsim: bad argument %s\n", a.c_str());  usage(); }
      std::string k = a.substr(1), v = argv[++i];
      if(k == "o")           outWav = v;
      else if(k == "truth")  truthFile = v;
      else if(k == "elem")   elemFile = v;
      else if(k == "t")      text = v;
      else if(k == "f")      textFile = v;
      else if(k == "groups") groups = atoi(v.c_str());
      else if(k == "script") scriptFile = v;
      else if(k == "fs")     fs = atoi(v.c_str());
      else if(k == "seed")   seed = strtoul(v.c_str(), nullptr, 10);
      else if(k == "lead")   lead = atof(v.c_str());
      else if(k == "qrm")    { qrm = sscanf(v.c_str(), "%lf,%lf,%lf", &qrmOff, &qrmSnr, &qrmWpm) == 3; if(!qrm) usage(); }
      else if(k == "qrn")    { if(sscanf(v.c_str(), "%lf,%lf", &qrnRate, &qrnAmp) != 2) usage(); }
      else if(!setParam(def, k, v))  { fprintf(stderr, "cwsim: unknown option -%s\n", k.c_str());  usage(); }
      }
   if(outWav.empty())  usage();
   rng.seed(seed);

   if(!scriptFile.empty())
      {
      std::ifstream in(scriptFile);
      if(!in)  { fprintf(stderr, "cwsim: can't read %s\n", scriptFile.c_str());  return 1; }
      std::string line;
      while(std::getline(in, line))
         {
         size_t p = line.find_first_not_of(" \t\r");
         if(p == std::string::npos || line[p] == '#')  continue;
         Segment s = def;
         size_t bar = line.find('|');
         std::string keys = (bar == std::string::npos) ? "" : line.substr(0, bar);
         s.text = (bar == std::string::npos) ? line : line.substr(bar + 1);
         std::istringstream ks(keys);
         std::string kv;
         while(ks >> kv)
            {
            size_t e = kv.find('=');
            if(e == std::string::npos || !setParam(s, kv.substr(0, e), kv.substr(e + 1)))
               { fprintf(stderr, "cwsim: bad script item %s\n", kv.c_str());  return 1; }
            }
         segs.push_back(s);
         }
      }
   else
      {
      Segment s = def;
      if(!textFile.empty())
         {
         std::ifstream in(textFile);
         if(!in)  { fprintf(stderr, "cwsim: can't read %s\n", textFile.c_str());  return 1; }
         std::stringstream ss;  ss << in.rdbuf();
         s.text = ss.str();
         }
      else if(groups > 0)
         s.text = randomGroups(groups);
      else
         s.text = text;
      segs.push_back(s);
      }
   if(segs.empty())  { fprintf(stderr, "cwsim: no text\n");  return 1; }

   // Key every segment
   std::vector<Element> el;
   double t = lead;
   for(size_t i=0; i<segs.size(); i++)
      {
      if(i > 0)  t += segs[i].gap;
      t = keySegment(segs[i], (int)i, t, el);
      }
   double total = t + lead;
   size_t N = (size_t)(total*fs) + 1;

   // An interfering station, random groups for the whole file
   Segment qrmSeg;
   std::vector<Element> qrmEl;
   if(qrm)
      {
      qrmSeg.f.wpm = qrmWpm;
      qrmSeg.c = segs[0].c;
      qrmSeg.c.pitch = segs[0].c.pitch + qrmOff;
      qrmSeg.c.snr = qrmSnr;
      qrmSeg.c.fade = 0.0;  qrmSeg.c.qsbp = 0.0;
      qrmSeg.text = randomGroups((int)(total/60.0*qrmWpm) + 5);
      keySegment(qrmSeg, -1, 0.3, qrmEl);
      }

   bool anyNoise = false;
   for(auto& s : segs)  if(s.c.snr < 90.0)  anyNoise = true;
   if(qrm && qrmSnr < 90.0)  anyNoise = true;
   const double noiseSD = 0.05;
   std::vector<float> y(N, 0.0f);

   // Add the keyed tone of a list of elements
   auto addTone = [&](const std::vector<Element>& els, const Segment* segOf0, bool isQrm) {
      // Fading: a sum of sinusoids with Gaussian distributed Doppler
      // frequencies gives a complex gain with E|g|^2 = 1, Rayleigh amplitude.
      const int NF = 32;
      std::vector<double> fdop(NF), ph(NF);
      int fadeSeg = -2;
      for(auto& e : els)
         {
         if(!e.mark)  continue;
         const Segment& s = isQrm ? *segOf0 : segs[e.seg];
         if(!isQrm && e.seg != fadeSeg)
            {
            fadeSeg = e.seg;
            for(int k=0; k<NF; k++)  { fdop[k] = 0.5*s.c.fade*gauss();  ph[k] = 2.0*M_PI*unif(); }
            }
         double A = (s.c.snr >= 90.0) ? 0.25 : noiseSD*sqrt(10000.0*pow(10.0, 0.1*s.c.snr)/fs);
         double r = 0.001*s.c.rise;
         if(r > 0.5*(e.t1 - e.t0))  r = 0.5*(e.t1 - e.t0);
         long i0 = (long)floor((e.t0 - 0.5*r)*fs), i1 = (long)ceil((e.t1 + 0.5*r)*fs);
         if(i0 < 0)  i0 = 0;
         if(i1 > (long)N)  i1 = (long)N;
         for(long i=i0; i<i1; i++)
            {
            double tt = (double)i/fs;
            double env = 1.0;
            if(r > 0.0)
               {
               if(tt < e.t0 + 0.5*r)       env = 0.5 - 0.5*cos(M_PI*(tt - (e.t0 - 0.5*r))/r);
               else if(tt > e.t1 - 0.5*r)  env = 0.5 + 0.5*cos(M_PI*(tt - (e.t1 - 0.5*r))/r);
               }
            else if(tt < e.t0 || tt >= e.t1)  env = 0.0;
            if(env <= 0.0)  continue;
            double phi = 2.0*M_PI*(s.c.pitch*tt + 0.5*(s.c.pdrift/60.0)*tt*tt);
            double gr = 1.0, gi = 0.0;
            if(!isQrm && s.c.fade > 0.0)
               {
               gr = gi = 0.0;
               for(int k=0; k<NF; k++)
                  {
                  double a = 2.0*M_PI*fdop[k]*tt + ph[k];
                  gr += cos(a);  gi += sin(a);
                  }
               gr /= sqrt((double)NF);  gi /= sqrt((double)NF);
               }
            double q = 1.0;
            if(!isQrm && s.c.qsbp > 0.0)
               q = pow(10.0, (0.5*s.c.qsbd*sin(2.0*M_PI*tt/s.c.qsbp))/20.0);
            y[i] += (float)(A*env*q*(gr*cos(phi) - gi*sin(phi)));
            }
         }
      };
   addTone(el, nullptr, false);
   if(qrm)
      {
      std::vector<Element> inFile;
      for(auto& e : qrmEl)  if(e.t1 < total)  inFile.push_back(e);
      addTone(inFile, &qrmSeg, true);
      }

   if(anyNoise)
      for(size_t i=0; i<N; i++)  y[i] += (float)(noiseSD*gauss());

   if(qrnRate > 0.0)
      {
      double tq = -log(1.0 - unif())/qrnRate;
      while(tq < total)
         {
         long i0 = (long)(tq*fs);
         double tauq = 0.0003*fs;
         for(long i=i0; i<(long)N && i < i0 + (long)(10*tauq); i++)
            y[i] += (float)(qrnAmp*noiseSD*exp(-(i - i0)/tauq)*gauss());
         tq += -log(1.0 - unif())/qrnRate;
         }
      }

   float peak = 0.0f;
   for(auto v : y)  if(fabsf(v) > peak)  peak = fabsf(v);
   if(peak > 0.95f)
      {
      fprintf(stderr, "cwsim: peak %.2f, scaled to 0.95\n", peak);
      for(auto& v : y)  v *= 0.95f/peak;
      }
   if(!wavWrite16(outWav, fs, y))  { fprintf(stderr, "cwsim: can't write %s\n", outWav.c_str());  return 1; }

   // Truth: the tokens that were sent, segments separated by a word space
   std::string truth;
   for(auto& s : segs)
      {
      std::vector<std::string> tk = morseTokenize(s.text), sent;
      for(auto& x : tk)  if(x == " " || morseCodeOf(x))  sent.push_back(x);
      if(!truth.empty() && !sent.empty())  truth += " ";
      truth += morseJoin(sent);
      }
   if(!truthFile.empty())
      {
      FILE* f = fopen(truthFile.c_str(), "w");
      if(f)  { fprintf(f, "%s\n", truth.c_str());  fclose(f); }
      }
   if(!elemFile.empty())
      {
      FILE* f = fopen(elemFile.c_str(), "w");
      if(f)
         {
         fprintf(f, "seg,type,start_s,end_s,length_dots,nominal_dots,char\n");
         static const char* mk[] = {"dot", "dash"};
         static const char* sk[] = {"elem_space", "char_space", "word_space"};
         for(auto& e : el)
            fprintf(f, "%d,%s,%.5f,%.5f,%.3f,%.3f,%s\n", e.seg,
                    e.mark ? mk[e.kind] : sk[e.kind], e.t0, e.t1,
                    (e.t1 - e.t0)*segs[e.seg].f.wpm/1.2, e.nominal, e.tok.c_str());
         fclose(f);
         }
      }
   fprintf(stderr, "cwsim: %s  %.1f s  %d Hz  %zu segment(s)  %zu characters\n",
           outWav.c_str(), total, fs, segs.size(), morseTokenize(truth).size());
   return 0;
   }
