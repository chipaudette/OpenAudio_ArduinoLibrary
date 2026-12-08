// morse.h  CW decoder test harness: the Morse table and text tokens.
// MIT License.  Copyright (c) 2026 Bob Larkin.
//
// Text is handled as a list of tokens.  A token is one character ("A"),
// a prosign written in angle brackets ("<AR>"), or a word space (" ").
// Prosigns that have a common one-character form are made the same token,
// so a decoder that prints '+' for AR is scored the same as "<AR>".

#pragma once
#include <string>
#include <vector>
#include <cctype>
#include <cstring>

struct MorseEntry { const char* tok; const char* code; };

static const MorseEntry morseTable[] = {
   {"A",".-"},   {"B","-..."}, {"C","-.-."}, {"D","-.."},  {"E","."},
   {"F","..-."}, {"G","--."},  {"H","...."}, {"I",".."},   {"J",".---"},
   {"K","-.-"},  {"L",".-.."}, {"M","--"},   {"N","-."},   {"O","---"},
   {"P",".--."}, {"Q","--.-"}, {"R",".-."},  {"S","..."},  {"T","-"},
   {"U","..-"},  {"V","...-"}, {"W",".--"},  {"X","-..-"}, {"Y","-.--"},
   {"Z","--.."},
   {"0","-----"}, {"1",".----"}, {"2","..---"}, {"3","...--"}, {"4","....-"},
   {"5","....."}, {"6","-...."}, {"7","--..."}, {"8","---.."}, {"9","----."},
   {".",".-.-.-"}, {",","--..--"}, {"?","..--.."}, {"/","-..-."},
   {"'",".----."}, {"-","-....-"}, {"\"",".-..-."}, {":","---..."},
   {";","-.-.-."}, {"@",".--.-."},
   {"<AR>",".-.-."}, {"<BT>","-...-"}, {"<KN>","-.--."}, {"<AS>",".-..."},
   {"<SK>","...-.-"}, {"<HH>","........"}, {"<SOS>","...---..."},
};
static const int morseTableSize = sizeof(morseTable)/sizeof(morseTable[0]);

// The Morse code of a token, or nullptr if it is not in the table
static inline const char* morseCodeOf(const std::string& tok) {
   for(int i=0; i<morseTableSize; i++)
      if(tok == morseTable[i].tok)  return morseTable[i].code;
   return nullptr;
   }

// The token for a Morse code string such as ".-", or "" if unknown
static inline std::string morseTokOf(const char* code) {
   for(int i=0; i<morseTableSize; i++)
      if(strcmp(code, morseTable[i].code) == 0)  return morseTable[i].tok;
   return "";
   }

// Split text into tokens.  Upper case, any white space becomes one " ",
// leading and trailing spaces are dropped.  "+", "=", "(" and "&" are the
// prosigns AR, BT, KN and AS.  Other characters are kept as they are, so
// a decoder's '#' or '*' still counts as an error.
static inline std::vector<std::string> morseTokenize(const std::string& s) {
   std::vector<std::string> t;
   bool space = false;
   for(size_t i=0; i<s.size(); i++)
      {
      unsigned char c = (unsigned char)s[i];
      if(isspace(c) || c == '_')  { space = true;  continue; }
      std::string tok;
      if(c == '<')
         {
         size_t e = s.find('>', i);
         if(e != std::string::npos && e - i <= 5)
            {
            tok = s.substr(i, e - i + 1);
            for(auto& ch : tok)  ch = (char)toupper((unsigned char)ch);
            i = e;
            }
         else
            tok = "<";
         }
      else if(c == '+')  tok = "<AR>";
      else if(c == '=')  tok = "<BT>";
      else if(c == '(')  tok = "<KN>";
      else if(c == '&')  tok = "<AS>";
      else  tok = std::string(1, (char)toupper(c));
      if(space && !t.empty())  t.push_back(" ");
      space = false;
      t.push_back(tok);
      }
   return t;
   }

static inline std::string morseJoin(const std::vector<std::string>& t) {
   std::string s;
   for(auto& x : t)  s += x;
   return s;
   }
