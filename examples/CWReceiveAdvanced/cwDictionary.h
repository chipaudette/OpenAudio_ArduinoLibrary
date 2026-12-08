/*
 * cwDictionary.h   Corrects decoded Morse text with word lists.
 * Used by CWReceiveAdvanced.ino.  This file is in the public domain.
 *
 * Errors in Morse are made in dots, dashes and spaces, not in letters, so
 * words are compared that way.  QTH is
 *       --.-/-/....        with / for a character space
 * and "Q TH" is --.-|-/....  with | for a word space.  They differ by one
 * space that was a bit long, a small error.  Each kind of error has a cost,
 * and the cost of a match is the least total that turns one into the other.
 *
 * Every word also has a cost for how rare it is: CW words least, then
 * English words in order.  Leaving the text as received has a cost, too,
 * that grows with its length, since names, places and call signs are in no
 * list.  The words received last are held, and the reading of them with
 * the least total cost is used: each word left alone, changed, or up to
 * three pieces joined into one word.
 *
 * To avoid doing damage:
 *   - Anything with a digit (call signs, reports) is never changed, except
 *     to join pieces that are then exactly a word in the lists, "7 3".
 *   - Prosigns, <AR>, are never changed.
 *   - A word received twice in a row the same way, as names and places are
 *     sent, is taken as correct.
 *   - One and two letter words are never made by changing a letter.
 *   - The text received may be only 1 character longer than the word it
 *     is changed to, or 2 for words of 6 or more.
 */
#ifndef _cwDictionary_h
#define _cwDictionary_h

#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>

#define CWW_MAX_WORDS  900
#define CWW_MAX_LEN     20          // Longest piece of text, characters
#define CWW_HOLD         4          // Words held; more helps joining, adds delay
#define CWW_JOIN         3          // Most pieces in one word
#define CWW_MAX_SYM    160          // Morse symbols in joined pieces

// Costs.  A step of 1 is a factor of 2.7 in probability.
struct cwwCosts {
   float longSpace  = 1.0f;         // Character space taken as a word space
   float flip       = 4.0f;         // Dot for dash, or dash for dot
   float element    = 3.5f;         // A dot or dash extra or missing
   float charSpace  = 3.8f;         // A character space extra or missing
   float unknown    = 1.7f;         // "*", a code that is no character
   float cwWord     = 6.5f;         // A word from the CW lists
   float engWord    = 7.0f;         // Most common English word; rarer cost more
   float keep       = 4.4f;         // Not in a list: this,
   float keepChar   = 1.9f;         //    and this for each character
   float joinWords  = 3.7f;         // Added if all of the pieces are words
   int   leastFix   = 3;            // Shortest word made from one piece by changing it
   float most3      = 7.6f;         // Most change in a word of 3 letters,
   float most5      = 7.6f;         //    of 4 or 5,
   float most6      = 9.4f;        //    and of 6 or more
   };

class CWDictionary {
public:
   cwwCosts cost;

   // outFunction is called with each finished word, the text as it was
   // received (with a space where pieces were joined), and whether they differ.
   void begin(void (*outFunction)(const char* word, const char* raw, bool changed))  { out = outFunction;  clear(); }

   // Add a list.  ranked: most common first, otherwise all are alike.
   void addWords(const char* list, bool ranked) {
      int rank = 0;
      for(const char* p=list; *p; )
         {
         while(*p && *p <= ' ')  p++;
         const char* q = p;
         while(*q > ' ')  q++;
         if(q > p && q - p <= CWW_MAX_LEN && nWords < CWW_MAX_WORDS)
            {
            word[nWords] = p;
            len[nWords] = (uint8_t)(q - p);
            rarity[nWords] = ranked ? cost.engWord + logf(1.0f + rank/20.0f) : cost.cwWord;
            rank++;
            nSym[nWords] = (uint8_t)toMorse(p, q - p, wsym, 0);
            nWords++;
            }
         p = q;
         }
      }

   // Forget what is held
   void clear(void)  { n = 0;  curLen = 0; }

   bool waiting(void)  { return n > 0 || curLen > 0; }

   // Next character of received text
   void put(char c) {
      if(c == ' ')  { endPiece();  return; }
      cur[curLen++] = c;
      if(curLen >= CWW_MAX_LEN)  endPiece();
      }

   // Put out everything held, such as when the sending stops
   void flush(void) {
      endPiece();
      while(n > 0)  putOne();
      }

private:
   struct Match { float c; int16_t w; };   // Cost, and word or -1 for none

   void (*out)(const char*, const char*, bool) = nullptr;
   const char* word[CWW_MAX_WORDS];
   uint8_t  len[CWW_MAX_WORDS], nSym[CWW_MAX_WORDS];
   float    rarity[CWW_MAX_WORDS];
   int      nWords = 0;

   char     piece[CWW_HOLD + 1][CWW_MAX_LEN + 1];
   Match    match[CWW_HOLD + 1][CWW_JOIN];  // For j+1 pieces starting here
   bool     twice[CWW_HOLD + 1];            // Same as the piece next to it
   int      n = 0;
   char     cur[CWW_MAX_LEN + 1];
   int      curLen = 0;
   char     rsym[CWW_MAX_SYM], wsym[CWW_MAX_SYM];

   static const char* code(char c) {
      static const char* const az[26] = {".-","-...","-.-.","-..",".","..-.","--.","....","..",
         ".---","-.-",".-..","--","-.","---",".--.","--.-",".-.","...","-","..-","...-",".--",
         "-..-","-.--","--.."};
      static const char* const d[10] = {"-----",".----","..---","...--","....-",".....",
         "-....","--...","---..","----."};
      if(c >= 'A' && c <= 'Z')  return az[c - 'A'];
      if(c >= '0' && c <= '9')  return d[c - '0'];
      switch(c)  {
         case '.': return ".-.-.-";   case ',': return "--..--";  case '?': return "..--..";
         case '/': return "-..-.";    case '\'': return ".----."; case '-': return "-....-";
         case '"': return ".-..-.";   case ':': return "---...";  case ';': return "-.-.-.";
         case '@': return ".--.-.";   }
      return "*";
      }

   // Append the Morse symbols of text to s, which has k already
   static int toMorse(const char* t, int tl, char* s, int k) {
      for(int i=0; i<tl; i++)
         {
         if(i > 0 && k < CWW_MAX_SYM)  s[k++] = '/';
         for(const char* p=code(t[i]); *p && k<CWW_MAX_SYM; p++)  s[k++] = *p;
         }
      return k;
      }

   static bool isSpace(char c)  { return c == '/' || c == '|'; }

   static bool isEnd(char c)    { return c == '?' || c == ',' || c == '.'; }

   // Least cost to turn the received symbols r into the word's symbols w.
   // Stops early when it has to be over limit.
   float distance(const char* r, int nr, const char* w, int nw, float limit) {
      static float D[CWW_MAX_SYM + 1];
      D[0] = 0.0f;
      for(int j=1; j<=nw; j++)  D[j] = D[j-1] + (isSpace(w[j-1]) ? cost.charSpace : cost.element);
      for(int i=1; i<=nr; i++)
         {
         char a = r[i-1];
         bool sa = isSpace(a);
         float extra = (a == '*') ? cost.unknown : (sa ? cost.charSpace : cost.element);
         if(a == '|')  extra += cost.longSpace;
         float diag = D[0];
         D[0] += extra;
         float least = D[0];
         for(int j=1; j<=nw; j++)
            {
            char b = w[j-1];
            bool sb = isSpace(b);
            float v = D[j] + extra;                                   // Not in the word
            float m = D[j-1] + (sb ? cost.charSpace : (a == '*' ? 0.3f : cost.element));
            if(m < v)  v = m;                                         // Missing
            if(sa == sb && a != '*')
               {
               m = diag + (a == b ? 0.0f : (sa ? cost.longSpace : cost.flip));
               if(m < v)  v = m;
               }
            diag = D[j];
            D[j] = v;
            if(v < least)  least = v;
            }
         if(least > limit)  return 1.0e9f;
         }
      return D[nw];
      }

   // Pieces i to i+np-1 as one text, without punctuation at the end
   int joined(int i, int np, char* t) {
      int k = 0;
      for(int j=i; j<i+np; j++)
         for(const char* p=piece[j]; *p; p++)  t[k++] = *p;
      while(k > 1 && isEnd(t[k-1]))  k--;
      t[k] = 0;
      return k;
      }

   int findExact(const char* t, int tl) {
      for(int w=0; w<nWords; w++)
         if(len[w] == tl && !strncmp(word[w], t, tl))  return w;
      return -1;
      }

   // The best word for np pieces starting at i
   Match findWord(int i, int np) {
      Match best = {1.0e9f, -1};
      char t[CWW_JOIN*CWW_MAX_LEN + 1];
      int tl = joined(i, np, t);
      bool digit = false, allWords = true;
      for(int j=0; j<tl; j++)
         {
         if(t[j] == '<')  return best;                                // Prosign
         if(t[j] >= '0' && t[j] <= '9')  digit = true;
         }
      for(int j=i; j<i+np; j++)
         {
         if(j < i+np-1 && isEnd(piece[j][strlen(piece[j]) - 1]))  return best;   // Sentence end
         char one[CWW_MAX_LEN + 1];
         int ol = joined(j, 1, one);
         if(findExact(one, ol) < 0)  allWords = false;
         }
      float add = (np > 1 && allWords) ? cost.joinWords : 0.0f;
      int ex = findExact(t, tl);
      if(ex >= 0)  { best.c = rarity[ex] + add + (np - 1)*cost.longSpace;  best.w = ex; }
      if(digit || (np == 1 && ex >= 0 && tl <= 2))  return best;

      int nr = 0, left = tl;
      for(int j=i; j<i+np; j++)
         {
         if(left == 0)  break;                                        // Only punctuation left
         if(j > i && nr < CWW_MAX_SYM)  rsym[nr++] = '|';
         int pl = strlen(piece[j]);
         if(pl > left)  pl = left;
         left -= pl;
         nr = toMorse(piece[j], pl, rsym, nr);
         }
      for(int w=0; w<nWords; w++)
         {
         int wl = len[w];
         if(wl < 3 || (np == 1 && wl < cost.leastFix))  continue;
         if(tl > wl + (wl >= 6 ? 2 : 1) || tl < wl - (wl >= 6 ? 2 : 1))  continue;
         float limit = best.c - rarity[w] - add;
         float most = maxChange(wl) + (np - 1)*cost.longSpace;
         if(limit > most)  limit = most;
         if(limit <= 0.0f || abs(nr - nSym[w])*cost.unknown > limit + 8.0f)  continue;
         int nw = toMorse(word[w], wl, wsym, 0);
         float d = distance(rsym, nr, wsym, nw, limit);
         if(d < limit)  { best.c = d + rarity[w] + add;  best.w = w; }
         }
      return best;
      }

   // The most change allowed, for a word of wl letters
   float maxChange(int wl)  { return (wl <= 3) ? cost.most3 : (wl <= 5 ? cost.most5 : cost.most6); }

   float keepCost(int i)  {
      char t[CWW_MAX_LEN + 1];
      return cost.keep + cost.keepChar*joined(i, 1, t);
      }

   void endPiece(void) {
      if(curLen == 0)  return;
      cur[curLen] = 0;
      curLen = 0;
      strcpy(piece[n], cur);
      twice[n] = false;
      if(n > 0 && strlen(cur) > 1 && !strcmp(piece[n-1], cur))  twice[n] = twice[n-1] = true;
      n++;
      // Matches that end with the new piece
      for(int np=1; np<=CWW_JOIN && np<=n; np++)  match[n-np][np-1] = findWord(n - np, np);
      if(n > CWW_HOLD)  putOne();
      }

   // Not if it changes a piece that was received twice
   bool allowed(int i, int np) {
      for(int j=i; j<i+np; j++)
         if(twice[j])
            {
            char t[CWW_JOIN*CWW_MAX_LEN + 1];
            int tl = joined(i, np, t), w = match[i][np-1].w;
            return np == 1 && len[w] == tl && !strncmp(word[w], t, tl);
            }
      return true;
      }

   // Find the best reading of all the pieces held, and put out its first word
   void putOne(void) {
      float best[CWW_HOLD + 2];
      int   np0 = 1;  int16_t w0 = -1;
      best[n] = 0.0f;
      for(int i=n-1; i>=0; i--)
         {
         best[i] = keepCost(i) + best[i+1];
         int np = 1;  int16_t w = -1;
         for(int k=1; k<=CWW_JOIN && i+k<=n; k++)
            if(match[i][k-1].w >= 0 && allowed(i, k) && match[i][k-1].c + best[i+k] < best[i])
               { best[i] = match[i][k-1].c + best[i+k];  np = k;  w = match[i][k-1].w; }
         if(i == 0)  { np0 = np;  w0 = w; }
         }
      char s[2*CWW_MAX_LEN + 1], raw[CWW_JOIN*(CWW_MAX_LEN + 1) + 1];
      bool changed = false;
      raw[0] = 0;
      for(int j=0; j<np0; j++)  { if(j)  strcat(raw, " ");  strcat(raw, piece[j]); }
      if(w0 < 0)  strcpy(s, piece[0]);
      else
         {
         int k = len[w0];
         memcpy(s, word[w0], k);
         s[k] = 0;
         // Put back the punctuation at the end, which may be a piece itself
         char t[CWW_JOIN*CWW_MAX_LEN + 1];
         int q = joined(0, np0, t);
         int total = 0;
         for(int j=0; j<np0; j++)  total += strlen(piece[j]);
         const char* last = piece[np0-1];
         int m = total - q, pl = strlen(last);
         if(m > pl)  m = pl;
         strcpy(s + k, last + pl - m);
         changed = (np0 > 1) || strcmp(s, piece[0]);
         }
      n -= np0;
      for(int i=0; i<n; i++)
         {
         strcpy(piece[i], piece[i+np0]);
         twice[i] = twice[i+np0];
         for(int k=0; k<CWW_JOIN; k++)  match[i][k] = match[i+np0][k];
         }
      if(out)  out(s, raw, changed);
      }
   };
#endif
