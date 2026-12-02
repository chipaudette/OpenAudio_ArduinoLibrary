/*
 * q65compare.c   Compare the Q65Loopback.ino decodes with WSJT-X decodes
 *
 * A Linux (or any PC) command line program.  It reads the Serial Monitor
 * output of a Q65Loopback.ino run and the q65_decodes.txt file that WSJT-X
 * writes, finds which transmissions each one decoded, and prints one result
 * per test plan entry, with the decode percentage for both decoders.
 *
 * BUILD
 *     gcc -O2 -Wall -o q65compare q65compare.c -lm
 *
 * USE
 *     q65compare [options] loopback.txt q65_decodes.txt [output.txt]
 *
 *   loopback.txt     The saved Serial Monitor output of Q65Loopback.ino.
 *                    It needs the "# ENTRY" lines, the TX, RX and MISS lines.
 *                    Other lines are ignored, and Serial Monitor time stamps
 *                    ("12:34:56.789 -> ") are removed.  If the log holds
 *                    more than one run ('=' pressed again), the last run is
 *                    used.
 *   q65_decodes.txt  WSJT-X writes this in its log directory, on Linux
 *                    ~/.local/share/WSJT-X/q65_decodes.txt.  One line per
 *                    decode, with the UTC of the period and the message in
 *                    the last fields.
 *   output.txt       Optional.  Without it the output goes to the terminal.
 *
 *   Options:
 *   -z hhmm      UTC (hhmm or hhmmss) when '=' was pressed.  Only needed if
 *                clockZeroUTC_hour was -1 in the plan, so the TX lines show
 *                "------" for UTC.  It overrides the UTC in the TX lines.
 *   -s N         Start reading q65_decodes.txt at line N.  WSJT-X keeps
 *                adding to this file, and the file has times but no dates,
 *                so old decodes at the same times of day would be counted.
 *                Better: rename the file before each run, and WSJT-X starts
 *                a new one.
 *   -v           Also list every transmission, with what each decoder did,
 *                and every WSJT-X false decode.
 *
 * HOW THE DECODES ARE MATCHED
 *   With UTC known (from the TX lines or -z), a WSJT-X decode is good if its
 *   period time and mode match a transmission and its message is the same.
 *   A WSJT-X decode inside an entry's time span that matches no
 *   transmission is FALSE for that entry.  Decodes at other times are not
 *   used.
 *   Without UTC, only the messages are matched, each decode to the first
 *   transmission of the same mode and message that has no match yet.  That
 *   works well with RANDOM_MESSAGE, but with a fixed message the decodes
 *   can't be put in the right periods, and false decodes are not counted.
 *
 * OUTPUT
 *   For each entry: its "# ENTRY" lines, then lines for each decoder with
 *   the decode count and percentage, false decodes and average SNR and DT,
 *   then how many were decoded by both, by only one, and by neither.  At the
 *   end, a tab separated table with one CMP line per entry for a spreadsheet:
 *     entry mode msg f0 SNR spread shape K offset drift AP list avg fTol
 *     sent  loop loop% wsjt wsjt%  loopF wsjtF  both loopOnly wsjtOnly
 *     loopSNR wsjtSNR loopDT wsjtDT
 *   With -v, each transmission is a TXC line:
 *     TXC entry n utc +elapsed msg loop wsjt loopSNR wsjtSNR loopDT wsjtDT
 *   and each WSJT-X false decode a WFALSE line:
 *     WFALSE entry utc mode SNR DT message
 *
 * Bob Larkin W7PUA, with Claude.   Public domain.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <ctype.h>
#include <math.h>

#define MAX_ENTRIES 200
#define MAX_LINE    1024
#define MAX_TOK     64

typedef struct {
   int   entry, n;
   int   period;          // T/R period, s
   char  mode[8];         // "15B", as WSJT-X writes it
   char  msg[40];
   long  t;               // UTC of the period start, s of day, -1 if unknown
   long  elapsed;         // s from '='
   long  pn;              // period number from '='
   int   loopOK, wsjtOK;
   float loopSnr, loopDt, wsjtSnr, wsjtDt;
   } Tx;

typedef struct {
   int   used;            // has an ENTRY line
   char  line[3][256];    // the three "# ENTRY" lines
   int   period;
   char  submode;
   int   nTx, every;
   char  msg[40];
   float f0, snr, spread, K, offset, drift, fTol;
   char  shape[16];
   int   ap, list, avg;
   int   loopFalse, wsjtFalse, wsjtDup;
   } Entry;

static Entry ent[MAX_ENTRIES + 1];        // ent[1] is entry 1
static Tx*   tx = NULL;
static int   nTx = 0, txSize = 0;
static FILE* out;

// ---------------------------------------------------------------- helpers

static void stripEnd(char* s) {
   int n = (int)strlen(s);
   while(n > 0 && (s[n-1] == '\n' || s[n-1] == '\r' || s[n-1] == ' ' || s[n-1] == '\t'))
      s[--n] = 0;
   }

// Split s in place at tabs.  Returns the number of fields.
static int splitTabs(char* s, char** f, int maxF) {
   int n = 0;
   f[n++] = s;
   while(*s && n < maxF)
      {
      if(*s == '\t')
         {
         *s = 0;
         f[n++] = s + 1;
         }
      s++;
      }
   return n;
   }

// Split s in place at white space.  Returns the number of tokens.
static int splitWhite(char* s, char** f, int maxF) {
   int n = 0;
   char* p = strtok(s, " \t");
   while(p && n < maxF)
      {
      f[n++] = p;
      p = strtok(NULL, " \t");
      }
   return n;
   }

// "hh:mm:ss" to seconds, -1 if bad
static long hmsToSec(const char* s) {
   int h, m, sec;
   if(sscanf(s, "%d:%d:%d", &h, &m, &sec) != 3) return -1;
   return 3600L*h + 60L*m + sec;
   }

// "hhmmss" or "hhmm" to seconds of day, -1 if bad
static long utcToSec(const char* s) {
   int n = (int)strlen(s);
   for(int i=0; i<n; i++)
      if(!isdigit((unsigned char)s[i])) return -1;
   long v = atol(s);
   if(n == 6) return 3600L*(v/10000) + 60L*((v/100)%100) + v%100;
   if(n == 4) return 3600L*(v/100) + 60L*(v%100);
   return -1;
   }

static void secToUtc(long t, char* s) {
   if(t < 0) { strcpy(s, "------"); return; }
   snprintf(s, 8, "%02ld%02ld%02ld", (t/3600)%24, (t/60)%60, t%60);
   }

// a - b in seconds of day, wrapped to -43200 .. 43199
static long tDiff(long a, long b) {
   long d = (a - b) % 86400L;
   if(d < 0) d += 86400L;
   if(d >= 43200L) d -= 86400L;
   return d;
   }

// The decode tokens dTok[0..nD-1] end with the k tokens of the message?
static int msgMatch(const char* msg, char** dTok, int nD) {
   char buf[64];
   char* m[16];
   strncpy(buf, msg, sizeof(buf)-1);
   buf[sizeof(buf)-1] = 0;
   int k = splitWhite(buf, m, 16);
   if(k == 0 || k > nD) return 0;
   for(int i=0; i<k; i++)
      if(strcasecmp(m[i], dTok[nD-k+i]) != 0) return 0;
   return 1;
   }

static Tx* newTx(void) {
   if(nTx >= txSize)
      {
      txSize = txSize ? 2*txSize : 1024;
      tx = realloc(tx, txSize*sizeof(Tx));
      if(!tx) { fprintf(stderr, "Out of memory\n"); exit(1); }
      }
   memset(&tx[nTx], 0, sizeof(Tx));
   return &tx[nTx++];
   }

static void clearRun(void) {
   memset(ent, 0, sizeof(ent));
   nTx = 0;
   }

static void usage(void) {
   fprintf(stderr,
      "Usage: q65compare [-z hhmm] [-s N] [-v] loopback.txt q65_decodes.txt [output.txt]\n"
      "  -z hhmm  UTC when '=' was pressed (if the TX lines show ------)\n"
      "  -s N     start reading q65_decodes.txt at line N\n"
      "  -v       list every transmission and WSJT-X false decode\n");
   exit(1);
   }

// ---------------------------------------------------------------- loopback log

// Returns the number of runs found.  Keeps the last one.
static int readLoopback(const char* name, long zero, int* nUtcIn) {
   FILE* f = fopen(name, "r");
   if(!f) { perror(name); exit(1); }
   char raw[MAX_LINE], line[MAX_LINE];
   char* fld[MAX_TOK];
   int runs = 0, lastEntry = 0, entryLines = 0;
   *nUtcIn = 0;
   clearRun();
   while(fgets(raw, sizeof(raw), f))
      {
      stripEnd(raw);
      // Remove a Serial Monitor time stamp, "12:34:56.789 -> "
      char* p = strstr(raw, "-> ");
      if(p && p - raw < 20 && isdigit((unsigned char)raw[0]))
         p += 3;
      else
         p = raw;
      strcpy(line, p);

      if(strncmp(line, "# Clock zeroed, RUN START", 25) == 0)
         {
         runs++;
         clearRun();
         lastEntry = 0;
         entryLines = 0;
         continue;
         }

      if(strncmp(line, "# ENTRY ", 8) == 0)
         {
         int e;
         if(sscanf(line, "# ENTRY %d", &e) != 1 || e < 1 || e > MAX_ENTRIES)
            continue;
         Entry* E = &ent[e];
         memset(E, 0, sizeof(Entry));
         E->used = 1;
         snprintf(E->line[0], sizeof(E->line[0]), "%s", line);
         char every[16] = "";
         sscanf(line, "# ENTRY %*d about %*s Q65-%d%c nTx %d %15s",
                &E->period, &E->submode, &E->nTx, every);
         E->every = (strcmp(every, "every") == 0);
         char* m = strstr(line, "  msg ");
         if(m) strncpy(E->msg, m + 6, 39);
         lastEntry = e;
         entryLines = 1;
         continue;
         }
      if(lastEntry && entryLines == 1 && strncmp(line, "#   f0 ", 7) == 0)
         {
         Entry* E = &ent[lastEntry];
         snprintf(E->line[1], sizeof(E->line[1]), "%s", line);
         sscanf(line, "# f0 %f Hz SNR %f dB spread %f Hz %15s K %f offset %f Hz drift %f",
                &E->f0, &E->snr, &E->spread, E->shape, &E->K, &E->offset, &E->drift);
         entryLines = 2;
         continue;
         }
      if(lastEntry && entryLines == 2 && strncmp(line, "#   Rx: ", 8) == 0)
         {
         Entry* E = &ent[lastEntry];
         char list[8] = "", avg[8] = "";
         snprintf(E->line[2], sizeof(E->line[2]), "%s", line);
         sscanf(line, "# Rx: maxAP %d list %7s averaging %7s fTol %f",
                &E->ap, list, avg, &E->fTol);
         E->list = (strcmp(list, "on") == 0);
         E->avg  = (strcmp(avg,  "on") == 0);
         entryLines = 0;
         continue;
         }

      int nf;
      if(strncmp(line, "TX\t", 3) == 0)
         {
         // TX  entry  n/nTx  utc  +hh:mm:ss  Q65-15B  message
         if((nf = splitTabs(line, fld, MAX_TOK)) < 7) continue;
         Tx* T = newTx();
         T->entry = atoi(fld[1]);
         T->n = atoi(fld[2]);
         T->elapsed = hmsToSec(fld[4][0] == '+' ? fld[4] + 1 : fld[4]);
         const char* md = strncmp(fld[5], "Q65-", 4) == 0 ? fld[5] + 4 : fld[5];
         strncpy(T->mode, md, 7);
         T->period = atoi(T->mode);
         strncpy(T->msg, fld[6], 39);
         T->pn = T->period > 0 ? T->elapsed / T->period : -1;
         long u = utcToSec(fld[3]);
         if(u >= 0) (*nUtcIn)++;
         if(zero >= 0)
            T->t = (zero + T->elapsed) % 86400L;
         else
            T->t = u;
         continue;
         }
      if(strncmp(line, "RX\t", 3) == 0)
         {
         // RX entry pn snr dt freq msg q# nAvg spread OK|FALSE
         if((nf = splitTabs(line, fld, MAX_TOK)) < 11) continue;
         int e = atoi(fld[1]);
         long pn = atol(fld[2]);
         int good = (strcmp(fld[nf-1], "OK") == 0);
         if(e < 1 || e > MAX_ENTRIES) continue;
         if(!good)
            {
            ent[e].loopFalse++;
            continue;
            }
         for(int i=nTx-1; i>=0; i--)
            if(tx[i].entry == e && tx[i].pn == pn)
               {
               tx[i].loopOK = 1;
               tx[i].loopSnr = (float)atof(fld[3]);
               tx[i].loopDt  = (float)atof(fld[4]);
               break;
               }
         continue;
         }
      }
   fclose(f);
   return runs;
   }

// ---------------------------------------------------------------- WSJT-X decodes

typedef struct { long nRead, nGood, nDup, nFalse, nOutside, nBad; } DecStats;

static void readDecodes(const char* name, long startLine, int timed, int verbose,
                        DecStats* ds, char wfalse[][160], int* nWfalse, int maxWfalse) {
   FILE* f = fopen(name, "r");
   if(!f) { perror(name); exit(1); }
   char line[MAX_LINE], copy[MAX_LINE];
   char* tok[MAX_TOK];
   long lineNum = 0;
   memset(ds, 0, sizeof(*ds));
   *nWfalse = 0;
   while(fgets(line, sizeof(line), f))
      {
      lineNum++;
      if(lineNum < startLine) continue;
      stripEnd(line);
      strcpy(copy, line);
      int nt = splitWhite(copy, tok, MAX_TOK);
      if(nt < 4) continue;
      long t = utcToSec(tok[0]);
      if(t < 0) { ds->nBad++; continue; }
      ds->nRead++;
      const char* mode = tok[1];
      int period = atoi(mode);
      float dt = NAN, snr = NAN;
      if(nt >= 22) { dt = (float)atof(tok[16]); snr = (float)atof(tok[18]); }
      // The message: after the 24 fixed fields, or the last 3 tokens
      int mStart = nt >= 25 ? 24 : (nt > 3 ? nt - 3 : 2);

      int found = -1, dup = 0;
      for(int i=0; i<nTx; i++)
         {
         Tx* T = &tx[i];
         if(strcasecmp(T->mode, mode) != 0) continue;
         if(timed && (T->t < 0 || labs(tDiff(t, T->t)) > period/2)) continue;
         if(!msgMatch(T->msg, tok, nt)) continue;
         if(T->wsjtOK) { dup = 1; continue; }
         found = i;
         break;
         }
      if(found >= 0)
         {
         tx[found].wsjtOK  = 1;
         tx[found].wsjtSnr = snr;
         tx[found].wsjtDt  = dt;
         ds->nGood++;
         continue;
         }
      if(dup) { ds->nDup++; continue; }

      // Not a transmission.  With times, FALSE if inside an entry's span.
      int fe = 0;
      if(timed)
         for(int e=1; e<=MAX_ENTRIES && !fe; e++)
            {
            long first = -1, last = -1;
            for(int i=0; i<nTx; i++)
               if(tx[i].entry == e && tx[i].t >= 0)
                  {
                  if(strcasecmp(tx[i].mode, mode) != 0) break;
                  if(first < 0) first = tx[i].t;
                  last = tx[i].t;
                  }
            if(first < 0) continue;
            long d = tDiff(t, first);
            if(d >= -period/2 && d <= tDiff(last, first) + period/2)
               fe = e;
            }
      if(fe)
         {
         ent[fe].wsjtFalse++;
         ds->nFalse++;
         if(verbose && *nWfalse < maxWfalse)
            {
            char msgTxt[128] = "";
            for(int i=mStart; i<nt; i++)
               {
               strncat(msgTxt, tok[i], sizeof(msgTxt) - strlen(msgTxt) - 2);
               if(i < nt-1) strcat(msgTxt, " ");
               }
            snprintf(wfalse[*nWfalse], 160, "WFALSE\t%d\t%s\t%s\t%.1f\t%.2f\t%s",
                     fe, tok[0], mode, snr, dt, msgTxt);
            (*nWfalse)++;
            }
         }
      else
         ds->nOutside++;
      }
   fclose(f);
   }

// ---------------------------------------------------------------- output

typedef struct {
   int sent, loop, wsjt, both, loopOnly, wsjtOnly;
   double lSnr, lDt, wSnr, wDt;
   } Counts;

static void count(int e, Counts* c) {
   memset(c, 0, sizeof(*c));
   for(int i=0; i<nTx; i++)
      {
      Tx* T = &tx[i];
      if(T->entry != e) continue;
      c->sent++;
      if(T->loopOK) { c->loop++; c->lSnr += T->loopSnr; c->lDt += T->loopDt; }
      if(T->wsjtOK) { c->wsjt++; c->wSnr += T->wsjtSnr; c->wDt += T->wsjtDt; }
      if(T->loopOK && T->wsjtOK) c->both++;
      else if(T->loopOK) c->loopOnly++;
      else if(T->wsjtOK) c->wsjtOnly++;
      }
   }

static double pct(int a, int b) { return b ? 100.0*a/b : 0.0; }

static void printAvg(int n, double s, int prec) {
   if(n) fprintf(out, "\t%.*f", prec, s/n);
   else  fprintf(out, "\t-");
   }

int main(int argc, char** argv) {
   long zero = -1, startLine = 1;
   int verbose = 0, a = 1;
   for(; a<argc && argv[a][0] == '-' && argv[a][1]; a++)
      {
      if(strcmp(argv[a], "-v") == 0)
         verbose = 1;
      else if(strcmp(argv[a], "-z") == 0 && a+1 < argc)
         {
         zero = utcToSec(argv[++a]);
         if(zero < 0 || zero >= 86400L)
            { fprintf(stderr, "-z %s: use hhmm or hhmmss\n", argv[a]);  return 1; }
         }
      else if(strcmp(argv[a], "-s") == 0 && a+1 < argc)
         startLine = atol(argv[++a]);
      else
         usage();
      }
   if(argc - a < 2 || argc - a > 3) usage();
   const char* logName = argv[a];
   const char* decName = argv[a+1];
   out = stdout;
   if(argc - a == 3)
      {
      out = fopen(argv[a+2], "w");
      if(!out) { perror(argv[a+2]);  return 1; }
      }

   int nUtcIn;
   int runs = readLoopback(logName, zero, &nUtcIn);
   if(nTx == 0)
      {
      fprintf(stderr, "%s: no TX lines found\n", logName);
      return 1;
      }
   int timed = 1;
   for(int i=0; i<nTx; i++)
      if(tx[i].t < 0) timed = 0;

   static char wfalse[5000][160];
   int nWfalse;
   DecStats ds;
   readDecodes(decName, startLine, timed, verbose, &ds, wfalse, &nWfalse, 5000);

   // ---- heading
   fprintf(out, "# q65compare   Q65Loopback.ino and WSJT-X decodes\n");
   fprintf(out, "#   Loopback log   %s", logName);
   if(runs > 1) fprintf(out, "   (%d runs in the log, the last one used)", runs);
   fprintf(out, "\n#   WSJT-X file    %s", decName);
   if(startLine > 1) fprintf(out, "   from line %ld", startLine);
   fprintf(out, "\n#   %d transmissions.  ", nTx);
   if(!timed)
      fprintf(out, "UTC unknown, matched by message only (use -z hhmm to match times).\n");
   else if(zero >= 0)
      fprintf(out, "Matched by time and message, '=' at %02ld%02ld%02ld UTC.\n",
              zero/3600, (zero/60)%60, zero%60);
   else
      fprintf(out, "Matched by time and message, UTC from the TX lines.\n");
   fprintf(out, "#   WSJT-X decodes read %ld:  good %ld  false %ld  repeated %ld  "
                "%s %ld\n", ds.nRead, ds.nGood, ds.nFalse, ds.nDup,
                timed ? "outside the run" : "not matched", ds.nOutside);
   if(timed && ds.nOutside > 0)
      fprintf(out, "#   (Decodes outside the run are not used.  The file has no dates, so\n"
                   "#   an old decode at a time inside the run counts as FALSE.  See -s.)\n");

   // ---- per entry
   for(int e=1; e<=MAX_ENTRIES; e++)
      {
      Counts c;
      count(e, &c);
      if(c.sent == 0) continue;
      Entry* E = &ent[e];
      fprintf(out, "\n");
      if(E->used)
         {
         for(int k=0; k<3; k++)
            if(E->line[k][0]) fprintf(out, "%s\n", E->line[k]);
         }
      else
         fprintf(out, "# ENTRY %d  (no ENTRY lines in the log)\n", e);
      fprintf(out, "#   Loopback  %3d of %3d decoded  %5.1f%%   false %3d",
              c.loop, c.sent, pct(c.loop, c.sent), E->loopFalse);
      if(c.loop) fprintf(out, "   avg SNR %6.1f  DT %5.2f", c.lSnr/c.loop, c.lDt/c.loop);
      fprintf(out, "\n#   WSJT-X    %3d of %3d decoded  %5.1f%%   false ",
              c.wsjt, c.sent, pct(c.wsjt, c.sent));
      if(timed) fprintf(out, "%3d", E->wsjtFalse);
      else      fprintf(out, "  ?");
      if(c.wsjt) fprintf(out, "   avg SNR %6.1f  DT %5.2f", c.wSnr/c.wsjt, c.wDt/c.wsjt);
      fprintf(out, "\n#   Both %d,  loopback only %d,  WSJT-X only %d,  neither %d\n",
              c.both, c.loopOnly, c.wsjtOnly, c.sent - c.both - c.loopOnly - c.wsjtOnly);
      if(verbose)
         {
         fprintf(out, "#TXC\tentry\tn\tutc\telapsed\tmessage\tloop\twsjt"
                      "\tloopSNR\twsjtSNR\tloopDT\twsjtDT\n");
         for(int i=0; i<nTx; i++)
            {
            Tx* T = &tx[i];
            if(T->entry != e) continue;
            char utc[8];
            secToUtc(T->t, utc);
            fprintf(out, "TXC\t%d\t%d\t%s\t+%02ld:%02ld:%02ld\t%s\t%s\t%s",
                    e, T->n, utc, T->elapsed/3600, (T->elapsed/60)%60, T->elapsed%60,
                    T->msg, T->loopOK ? "OK" : "miss", T->wsjtOK ? "OK" : "miss");
            if(T->loopOK) fprintf(out, "\t%.0f", T->loopSnr); else fprintf(out, "\t-");
            if(T->wsjtOK) fprintf(out, "\t%.1f", T->wsjtSnr); else fprintf(out, "\t-");
            if(T->loopOK) fprintf(out, "\t%.1f", T->loopDt);  else fprintf(out, "\t-");
            if(T->wsjtOK) fprintf(out, "\t%.2f", T->wsjtDt);  else fprintf(out, "\t-");
            fprintf(out, "\n");
            }
         int any = 0;
         for(int i=0; i<nWfalse; i++)
            if(atoi(wfalse[i] + 7) == e)
               {
               if(!any) fprintf(out, "#WFALSE\tentry\tutc\tmode\tSNR\tDT\tmessage\n");
               any = 1;
               fprintf(out, "%s\n", wfalse[i]);
               }
         }
      }

   // ---- table
   fprintf(out, "\n# SUMMARY\n");
   fprintf(out, "#CMP\tentry\tmode\tmsg\tf0\tSNR\tspread\tshape\tK\toffset\tdrift"
                "\tAP\tlist\tavg\tfTol\tsent\tloop\tloop%%\twsjt\twsjt%%\tloopF\twsjtF"
                "\tboth\tloopOnly\twsjtOnly\tloopSNR\twsjtSNR\tloopDT\twsjtDT\n");
   for(int e=1; e<=MAX_ENTRIES; e++)
      {
      Counts c;
      count(e, &c);
      if(c.sent == 0) continue;
      Entry* E = &ent[e];
      const char* msgType = strcmp(E->msg, "RANDOM") == 0 ? "RANDOM" : "FIXED";
      fprintf(out, "CMP\t%d\tQ65-%d%c\t%s\t%.1f\t%.1f\t%.2f\t%c\t%.2f\t%.2f\t%.3f"
                   "\t%d\t%d\t%d\t%.0f",
              e, E->period, E->submode ? E->submode : '?', msgType, E->f0, E->snr,
              E->spread, E->shape[0] ? E->shape[0] : '?', E->K, E->offset, E->drift,
              E->ap, E->list, E->avg, E->fTol);
      fprintf(out, "\t%d\t%d\t%.1f\t%d\t%.1f\t%d", c.sent, c.loop, pct(c.loop, c.sent),
              c.wsjt, pct(c.wsjt, c.sent), E->loopFalse);
      if(timed) fprintf(out, "\t%d", E->wsjtFalse);
      else      fprintf(out, "\t-");
      fprintf(out, "\t%d\t%d\t%d", c.both, c.loopOnly, c.wsjtOnly);
      printAvg(c.loop, c.lSnr, 1);
      printAvg(c.wsjt, c.wSnr, 1);
      printAvg(c.loop, c.lDt, 2);
      printAvg(c.wsjt, c.wDt, 2);
      fprintf(out, "\n");
      }
   if(out != stdout) fclose(out);
   free(tx);
   return 0;
   }
