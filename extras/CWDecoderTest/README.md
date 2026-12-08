# CW Decoder Test Harness

PC programs (Linux, g++) for measuring how well a Morse code decoder copies,
before and while it becomes an OpenAudio_ArduinoLibrary class. It sits in
`extras/`, which the Arduino IDE does not compile. MIT License.

| Program | What it does |
|---|---|
| `bin/cwsim` | Text to a WAV file, with a sending "fist" and a radio channel. Writes the truth text and, optionally, every element's timing. |
| `bin/cwdecode` | Runs a decoder on a WAV file, in 128-sample blocks as on the Teensy, and prints the text. |
| `bin/cwscore` | Compares decoded text with the truth and gives the character error rate. |
| `sweep.sh` | Error rate against SNR for six fists, averaged over several random seeds. |

## Build and run

```bash
./build.sh
./sweep.sh baseline 3
```

The sweep's work files go in `work/`. `bin/` and `work/` are in `.gitignore`.

## cwsim

Run it with no arguments to see every option. The main ones:

- **Text:** `-t "CQ DE K7ABC <AR>"`, `-f file`, `-groups N` (random 5-character groups, so a decoder gets no help from language), or `-script file`. A script has one segment per line, each with its own fist and channel, which suits a QSO or a change of station. See `texts/qso_script.txt`.
- **Fist:**
  - `-wpm`
  - `-dash` (dash/dot ratio)
  - `-weight` (dots added to every mark and taken from the next space)
  - `-ecs -ccs -cws` (element, character and word spaces, in dots)
  - `-jitter` and `-sjitter` (random timing spread of marks and spaces, as the sd of the natural log, so 0.1 is about 10%)
  - `-sdrift` (slow speed wander)
  - `-bug 1` (dots and the spaces after them machine-timed, dashes by hand)
- **Channel:**
  - `-pitch` and `-pdrift` (Hz per minute)
  - `-snr`: dB in 2500 Hz, key down, as WSJT-X defines it. Gaussian white noise. 90 or more adds no noise.
  - `-rise` (key click shaping, ms)
  - `-fade` (Rayleigh fading, Doppler spread in Hz)
  - `-qsbp -qsbd` (slow QSB)
  - `-qrm offset,snr,wpm` (an interfering station)
  - `-qrn rate,amplitude` (impulse noise)
- **Element timing:** `-elem file.csv` lists every element's start, end and length in dots. Use it to check what a decoder's speed and ratio estimates should be.

## cwscore

```bash
bin/cwscore truth.txt decoded.txt -v
```

- **CER:** all errors (substitutions, insertions, deletions) over the number of truth characters, word spaces included.
- **CER-nosp:** the characters alone, with spaces removed from both texts first.
- `-skip N` scores only after the first N characters, to separate acquisition from steady copy.
- `-v` prints the alignment.
- Prosigns can be written either way: `+` = `<AR>`, `=` = `<BT>`, `(` = `<KN>`, `&` = `<AS>`.

## Adding a decoder

1. Wrap it in the `Decoder` interface in `src/decoder.h`. `src/dec_baseline.cpp` shows how.
2. List it in `src/decoders.cpp` and add its files to `build.sh`.

A library class compiles unchanged against the PC stand-ins in `stub/` (Arduino.h, arm_math.h, AudioStream_F32.h). The harness gives it blocks with `feed()`, which calls the class's own `update()`.

## Real audio

`cwdecode` reads any WAV: 8 to 32-bit PCM or float, any rate, first channel. Convert MP3 recordings first, for example:

```bash
ffmpeg -i in.mp3 -ac 1 -ar 12000 out.wav
```

For a score, put the sent text in a file. ARRL W1AW code practice files come with their text. Hand-sent recordings of a known text are the most valuable test material.

## radioCWDemodulator_F32 (decoder "cwdemod")

The library class compiles here unchanged (`build.sh` copies it next to the
stand-ins).  Options can be set from the environment for experiments:
`CWD_LANG`, `CWD_LATENCY`, `CWD_SQUELCH`, `CWD_ACQ` (minimum acquisition
seconds), `CWD_MINSNR`, `CWD_GAP`; `CWD_VERBOSE=1` prints the status every
5 s.  `CWD_CFLAGS=-DCWD_DEBUG ./build.sh` builds it with its internal
printouts (every element, levels, speed search, fit).

Character error rate, % (CER-nosp), 3 seeds, speed range 5 to 60 WPM, the
language preference on (its default; the groups are random, so it doesn't
help here):

| fist | -15 dB | -12 dB | -9 dB | -6 dB | -3 dB | 0 dB | +5 dB | no noise |
|---|---|---|---|---|---|---|---|---|
| ideal 20 WPM | 97 | 80 | 19 | 3 | 0 | 0 | 0 | 0 |
| straight key 15 | 110 | 55 | 5 | 2 | 1 | 1 | 1 | 1 |
| bug 25 | 100 | 99 | 49 | 3 | 0 | 0 | 0 | 0 |
| 40 WPM | 95 | 97 | 112 | 15 | 1 | 0 | 0 | 0 |
| slow 8 | 67 | 9 | 0 | 0 | 0 | 0 | 0 | 0 |
| 20 WPM, 2 Hz fading | 169 | 129 | 119 | 127 | 100 | 96 | 79 | 63 |

About 100% at the left is mostly nothing printed: below about 8 dB SNR in
the detection bandwidth (about 2/dot Hz) the decoder stays quiet.  The
breakdown follows detection theory: about -9 dB at 20 WPM, -6 dB at 40,
-13 dB at 8.

- QSO script (three stations, one a heavy hand at 16 WPM, one a bug at
  30 WPM and -6 dB): 1.6% CER, word spaces included.
- Farnsworth, 13 WPM characters with 7 WPM overall spacing, 0 dB: no errors;
  reports 14.1 and 7.2 WPM.
- Fading, 20 WPM, cwdemod / baseline (10-30 WPM), CER-nosp %:

| Doppler spread | +10 dB | 0 dB | -3 dB |
|---|---|---|---|
| 0.1 Hz (slow, deep QSB) | 14 / 32 | 60 / 72 | 88 / 95 |
| 0.3 Hz | 16 / 43 | 25 / 74 | 39 / 101 |
| 1 Hz | 42 / 84 | 59 / 102 | 68 / 109 |
| 2 Hz | 74 / 121 | 96 / 132 | 100 / 135 |

Fading is the main thing still to improve.

## Baseline: the AudioAnalyzeMorse_F32 experiment

The baseline is the experimental decoder in the library root, with the Q 3.5 bandpass of its example in front. Character error rate, % (CER-nosp), 2 seeds, a speed range of 10 to 30 WPM:

| fist | −9 dB | −3 dB | 0 dB | +5 dB | +10 dB | no noise |
|---|---|---|---|---|---|---|
| ideal 20 WPM | 94 | 111 | 29 | 4 | 0 | 0 |
| straight key 15 | 93 | 127 | 55 | 8 | 4 | 4 |
| bug 25 | 92 | 93 | 38 | 16 | 16 | 15 |
| 40 WPM | 96 | 88 | 93 | 92 | 89 | 90 (above its 30 WPM limit) |
| slow 8 | 159 | 313 | 90 | 20 | 1 | 1 |
| 20 WPM, 2 Hz fading | 94 | 137 | 137 | 125 | 126 | 123 |

Over 100% means many inserted characters from noise.

- With the 5 to 60 WPM range asked of the new decoder, it fails even on a clean 20 WPM signal, because it can't find the speed.
- It never prints word spaces.
- The QSO script (`texts/qso_script.txt`, three stations) scores 120% or worse.
