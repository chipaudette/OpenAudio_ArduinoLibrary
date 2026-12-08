#!/bin/bash
# Build the CW decoder test harness: cwsim, cwscore and cwdecode, into bin/
set -e
cd "$(dirname "$0")"
LIB=../..
mkdir -p bin
CXX="g++ -O2 -Wall -Wextra -std=c++17 $CWD_CFLAGS"
$CXX -o bin/cwsim   src/cwsim.cpp
$CXX -o bin/cwscore src/cwscore.cpp
# Library decoders compile against the PC stand-ins in stub/ (found first)
# Classes that use quoted includes are copied next to the stand-ins, so the
# stand-ins are found instead of the real library headers.
mkdir -p bin/libsrc
cp stub/* bin/libsrc/
cp $LIB/radioCWDemodulator_F32.h $LIB/radioCWDemodulator_F32.cpp bin/libsrc/
$CXX -Wno-unused-parameter -Wno-unused-variable -Istub -Ibin/libsrc -Isrc -I$LIB -o bin/cwdecode \
     src/cwdecode.cpp src/decoders.cpp src/dec_baseline.cpp src/dec_cwdemod.cpp \
     $LIB/AudioAnalyzeMorse_F32.cpp bin/libsrc/radioCWDemodulator_F32.cpp
echo "Built bin/cwsim bin/cwscore bin/cwdecode"
