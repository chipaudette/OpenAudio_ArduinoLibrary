// cwscore.cpp  CW decoder test harness: score decoded text against the truth.
// MIT License.  Copyright (c) 2026 Bob Larkin.
//
//   cwscore truth.txt decoded.txt [-v] [-q] [-skip N]
//
// Both texts are split into tokens (see morse.h): characters, prosigns and
// word spaces.  The minimum edit distance (Levenshtein) between them gives
// the substitutions, insertions and deletions.
//
//   CER        all errors over the number of truth tokens, spaces included
//   CER-nosp   the same with every space removed first.  This scores the
//              characters alone, so a decoder that runs words together or
//              splits them is not charged for it here.
//   Words      word spaces missed and extra word spaces, from the CER
//              alignment.
//
// -skip N  count errors only after the first N truth tokens, to separate
//          the acquisition at the start from steady copy.
// -v       print the alignment.
// -q       print only:  CER CER-nosp  (percent)

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>
#include <fstream>
#include <sstream>
#include "morse.h"

struct Score { int n = 0, sub = 0, ins = 0, del = 0, spMiss = 0, spExtra = 0;
               std::string a, b; };

// Align ref (truth) and hyp.  Errors are counted only where the truth index
// is skip or more.
static Score align(const std::vector<std::string>& r, const std::vector<std::string>& h, int skip, bool show) {
   size_t R = r.size(), H = h.size();
   std::vector<std::vector<int>> d(R + 1, std::vector<int>(H + 1));
   for(size_t i=0; i<=R; i++)  d[i][0] = (int)i;
   for(size_t j=0; j<=H; j++)  d[0][j] = (int)j;
   for(size_t i=1; i<=R; i++)
      for(size_t j=1; j<=H; j++)
         {
         int c = d[i-1][j-1] + (r[i-1] == h[j-1] ? 0 : 1);
         int x = d[i-1][j] + 1, y = d[i][j-1] + 1;
         d[i][j] = c < x ? (c < y ? c : y) : (x < y ? x : y);
         }
   Score s;
   s.n = (int)R - skip;
   if(s.n < 0)  s.n = 0;
   std::vector<std::string> A, B;
   size_t i = R, j = H;
   while(i > 0 || j > 0)
      {
      bool count = (i > 0 ? (int)i - 1 : 0) >= skip;
      if(i > 0 && j > 0 && d[i][j] == d[i-1][j-1] + (r[i-1] == h[j-1] ? 0 : 1))
         {
         if(r[i-1] != h[j-1] && count)
            {
            s.sub++;
            if(r[i-1] == " ")  s.spMiss++;
            if(h[j-1] == " ")  s.spExtra++;
            }
         A.push_back(r[i-1]);  B.push_back(h[j-1]);  i--;  j--;
         }
      else if(i > 0 && d[i][j] == d[i-1][j] + 1)
         {
         if(count)  { s.del++;  if(r[i-1] == " ")  s.spMiss++; }
         A.push_back(r[i-1]);  B.push_back("~");  i--;
         }
      else
         {
         if(count)  { s.ins++;  if(h[j-1] == " ")  s.spExtra++; }
         A.push_back("~");  B.push_back(h[j-1]);  j--;
         }
      }
   if(show)
      for(size_t k=A.size(); k-- > 0; )
         {
         std::string x = A[k] == " " ? "_" : A[k], y = B[k] == " " ? "_" : B[k];
         size_t w = x.size() > y.size() ? x.size() : y.size();
         x.resize(w, ' ');  y.resize(w, ' ');
         s.a += x;  s.b += y;
         }
   return s;
   }

static std::string readAll(const char* path) {
   std::ifstream in(path);
   if(!in)  { fprintf(stderr, "cwscore: can't read %s\n", path);  exit(1); }
   std::stringstream ss;  ss << in.rdbuf();
   return ss.str();
   }

int main(int argc, char** argv) {
   const char* files[2] = {nullptr, nullptr};
   int nf = 0, skip = 0;
   bool verbose = false, quiet = false;
   for(int i=1; i<argc; i++)
      {
      if(!strcmp(argv[i], "-v"))  verbose = true;
      else if(!strcmp(argv[i], "-q"))  quiet = true;
      else if(!strcmp(argv[i], "-skip") && i + 1 < argc)  skip = atoi(argv[++i]);
      else if(nf < 2)  files[nf++] = argv[i];
      }
   if(nf < 2)
      {
      fprintf(stderr, "cwscore truth.txt decoded.txt [-v] [-q] [-skip N]\n");
      return 1;
      }
   std::vector<std::string> r = morseTokenize(readAll(files[0]));
   std::vector<std::string> h = morseTokenize(readAll(files[1]));
   std::vector<std::string> r2, h2;
   int skip2 = 0;
   for(size_t i=0; i<r.size(); i++)
      if(r[i] != " ")  { r2.push_back(r[i]);  if((int)i < skip)  skip2++; }
   for(auto& x : h)  if(x != " ")  h2.push_back(x);

   Score s  = align(r, h, skip, verbose);
   Score s2 = align(r2, h2, skip2, false);
   double cer  = s.n  ? 100.0*(s.sub + s.ins + s.del)/s.n : 0.0;
   double cer2 = s2.n ? 100.0*(s2.sub + s2.ins + s2.del)/s2.n : 0.0;
   if(quiet)
      { printf("%.2f %.2f\n", cer, cer2);  return 0; }
   if(verbose)
      {
      const size_t W = 100;
      for(size_t k=0; k<s.a.size(); k+=W)
         {
         printf("truth   %s\n", s.a.substr(k, W).c_str());
         printf("decoded %s\n", s.b.substr(k, W).c_str());
         std::string m;
         for(size_t q=k; q<k+W && q<s.a.size(); q++)  m += (s.a[q] == s.b[q]) ? ' ' : '^';
         printf("        %s\n\n", m.c_str());
         }
      }
   printf("Truth tokens %d%s  decoded tokens %zu\n", s.n,
          skip ? " (after skip)" : "", h.size());
   printf("CER       %6.2f %%   (sub %d  ins %d  del %d)\n", cer, s.sub, s.ins, s.del);
   printf("CER-nosp  %6.2f %%   (sub %d  ins %d  del %d)\n", cer2, s2.sub, s2.ins, s2.del);
   printf("Words     word spaces missed %d, extra %d\n", s.spMiss, s.spExtra);
   return 0;
   }
