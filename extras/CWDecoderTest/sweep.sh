#!/bin/bash
# sweep.sh  Character error rate of a decoder against SNR, for several fists.
#   ./sweep.sh [decoder] [seeds] [-- extra cwdecode options]
#   ./sweep.sh baseline 3 -- -min 10 -max 30
# Random 5 character groups (no help from language), about a minute each.
# Prints two tables: CER-nosp (characters alone) and CER (with word spaces).
cd "$(dirname "$0")"
DEC=${1:-baseline}; SEEDS=${2:-3}; shift 2 2>/dev/null
[ "$1" == "--" ] && shift
EXTRA="$*"
SNRS="-18 -15 -12 -9 -6 -3 0 5 10 99"
declare -A FIST
FIST[ideal20]="-wpm 20"
FIST[straight15]="-wpm 15 -dash 3.4 -weight 0.15 -jitter 0.15 -sdrift 0.08 -ccs 3.8 -cws 8"
FIST[bug25]="-wpm 25 -bug 1 -dash 3.8 -jitter 0.12 -ccs 2.6 -cws 6"
FIST[fast40]="-wpm 40 -jitter 0.05"
FIST[slow8]="-wpm 8 -ccs 5 -cws 12 -jitter 0.1"
FIST[fade20]="-wpm 20 -jitter 0.05 -fade 2"
ORDER="ideal20 straight15 bug25 fast40 slow8 fade20"
W=work/sweep_$DEC; mkdir -p $W
job() {  # fist snr seed
   local f=$1 s=$2 k=$3 n=$W/$1_$2_$3 wpm g
   wpm=$(echo ${FIST[$f]} | awk '{print $2}'); g=$(( wpm < 10 ? 10 : wpm ))
   bin/cwsim ${FIST[$f]} -snr $s -seed $k -groups $g -o $n.wav -truth $n.truth 2>/dev/null
   bin/cwdecode -d $DEC $EXTRA $n.wav > $n.dec 2>/dev/null
   echo "$f $s $k $(bin/cwscore -q $n.truth $n.dec)" ; rm -f $n.wav
}
export -f job; export W DEC EXTRA; for f in $ORDER; do export "F_$f=${FIST[$f]}"; done
for f in $ORDER; do for s in $SNRS; do for k in $(seq 1 $SEEDS); do echo "$f $s $k"; done; done; done |
   xargs -P $(nproc) -n 3 bash -c 'declare -A FIST; for v in ${!F_*}; do FIST[${v#F_}]="${!v}"; done; job "$@"' _ > $W/results.txt
echo "Decoder $DEC $EXTRA   seeds $SEEDS   (99 = no noise)"
for col in 5 4; do
   [ $col == 5 ] && echo "CER-nosp %, characters alone, by SNR dB in 2500 Hz" || echo "CER % with word spaces"
   printf "%-11s" "fist"; for s in $SNRS; do printf "%7s" $s; done; echo
   for f in $ORDER; do printf "%-11s" $f
      for s in $SNRS; do awk -v f=$f -v s=$s -v c=$col '$1==f&&$2==s{t+=$c;n++}END{printf "%7.1f", n?t/n:-1}' $W/results.txt; done; echo
   done; echo
done
