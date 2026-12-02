/*
 * Q65LoopbackPlan.h    Test plan for Q65Loopback.ino
 *
 * This file is the only thing that needs to be edited to set up a test
 * run.  It holds a few run-wide settings and the array testPlan[].  Each
 * entry of testPlan[] is one test point: a number of transmissions, all
 * with the same settings, each decoded by the Teensy's own Q65 decoder.
 * The entries are run in order, one after the other, with no attention.
 * Each entry ends with one RESULT line, and the end of the run reprints
 * all the RESULT lines together as a table.
 *
 * This plan is compiled into the INO and is the plan in use at power up.
 * To change plans without recompiling, the same text can be put in a
 * file on an SD card and loaded with the 'l' command; see
 * Q65Plan_example.txt.  Entry lines can be copied between the two.
 *
 * The layout is the same as Q65StatisticsPlan.h (Q65TransmitStatistics),
 * with these changes, since the transmitter and receiver share one
 * self-contained clock:
 *  - No startTime_min.  Each entry starts at the first period of its own
 *    length (an even one for even-only entries) after the one before it
 *    is decoded.  The clock is zeroed only by '='.
 *  - Receiver settings are added at the end of each entry: maxAP,
 *    listDecode, averaging and fTol_Hz.
 *
 * HOW TO RUN A TEST
 *  1 - Edit this file and upload the INO.  At startup it checks the plan,
 *      prints it as a table with the estimated run time, and waits.  The
 *      LED on pin 13 flashes briefly twice a second while waiting.
 *  2 - To compare with WSJT-X, feed it the Audio Adaptor output and set
 *      it to Q65 with the same T/R period and submode.
 *  3 - Press '=' in the Serial Monitor at the top of a UTC minute that is
 *      a multiple of 10 (hh:00, hh:10 ...).  That lines up the period
 *      boundaries with WSJT-X for every T/R period, including 120 and
 *      300 s.  The run starts.  From then on the LED is ON for even and
 *      OFF for odd T/R periods, to check against the WSJT-X clock, and
 *      'c' prints the clock.
 *  4 - Save the Serial Monitor output, or capture it with a terminal
 *      program.  The lines are tab separated for a spreadsheet:
 *        TX      one per transmission, with UTC like ALL.TXT
 *        RX      one per decode, marked OK or FALSE
 *        MISS    a transmission that was not decoded
 *        RESULT  one per entry, the totals for that test point
 *      Lines starting with # are comments.
 *  5 - '=' restarts the run from entry 1, 'x' stops it.
 *
 * RUN-WIDE SETTINGS
 *  clockZeroUTC_hour, clockZeroUTC_min  The UTC time at which '=' will be
 *                  pressed.  The TX lines then print UTC times that match
 *                  the WSJT-X ALL.TXT file.  Set clockZeroUTC_hour to -1
 *                  to print only the time since '='.
 *  randomSeedQ65   Seed for the random messages and the fading.  The same
 *                  seed gives the same messages and fading on every run.
 *                  (The added noise is not controlled by this seed.)
 *  defaultMyCall   My call for the decoder when a message starts with CQ
 *                  (only used for AP and list decoding).
 *
 * testPlan[] ENTRIES, in order:
 *  period_s       T/R period, 15, 30, 60, 120 or 300 s.
 *  submode        'A' to 'E'.
 *  nTx            Number of transmissions, 1 or more.  If a decode runs
 *                 past the start of the next period, that period is
 *                 skipped (shown as "# LATE") and the transmission is made
 *                 in a later period, so nTx are always sent.
 *  everyPeriod    false: transmit in even periods only, as in a QSO.  The
 *                 odd periods carry noise only and are still decoded, so
 *                 any decode there counts as FALSE.
 *                 true: transmit in every period, twice as fast.
 *  message        A fixed message, such as "VE7NX W7PUA CN84", or
 *                 RANDOM_MESSAGE, a new message each transmission: two
 *                 random calls from Canada, the USA or Mexico and a
 *                 random 4-character grid, such as "XE2KQ WB4TJ FK47".
 *  f0_Hz          Sync tone frequency, Hz.  Also the Rx frequency.
 *  snr_dB         SNR in 2500 Hz, -45 to 0 dB.  With fading, the average.
 *  spread_Hz      Doppler spread, Hz, 0 to 50.  0 is no fading.
 *  shape          Q65_SPREAD_GAUSS or Q65_SPREAD_LORENTZ (WSJT-X q65sim).
 *  ricianK        Rician K factor.  0 is pure Rayleigh fading.
 *  offset_Hz      Doppler offset of the whole signal, Hz.
 *  drift_HzPerSec Doppler drift during each transmission, Hz/s.
 *  maxAP          Receiver: highest AP type, 0 (no AP) to 3.  The decoder
 *                 is given the calls (and grid) of each message as it is
 *                 sent, as a station in the QSO would know them: the
 *                 first call is My Call, the second is DX Call.
 *  listDecode     Receiver: list decoding on/off.  Needs the calls, as AP.
 *  averaging      Receiver: averaging on/off.  Averages are cleared at the
 *                 start of each entry.  Only useful with a fixed message.
 *  fTol_Hz        Receiver: Rx frequency tolerance, Hz, 10 to 400.  It must
 *                 cover any offset_Hz and drift.
 *
 * Run time: an entry with everyPeriod false takes about 2*nTx*period_s,
 * so 50 transmissions of Q65-60 take 100 minutes, and of Q65-300, 8.3 hours.
 *
 * EDITING THE PLAN
 * Below the array headings is a set of example entries, each commented
 * out with //.  To use one, copy its line into the active part of the
 * array, remove the // and change the values.  End every entry with a
 * comma, even the last one.  At least one active entry is needed.
 */

// UTC time when '=' will be pressed.  Hour -1 for time since '=' only.
const int clockZeroUTC_hour = -1;
const int clockZeroUTC_min  =  0;

const uint32_t randomSeedQ65 = 12345;
const char*    defaultMyCall = "W7PUA";

Q65LoopTest testPlan[] = {
//  period sub- nTx every   message              f0      SNR   spread  shape              K    offset drift   maxAP list   avg    fTol
//  s      mode     Period                       Hz      dB    Hz                              Hz     Hz/s                         Hz

// ---- EXAMPLES, for reference.  Copy a line below the examples and remove the // to use it.
// Q65-60A, fixed message, no fading, near the decode threshold, no AP
// {  60,  'A', 50, false, "VE7NX W7PUA CN84",  1000.0, -26.0,  0.0, Q65_SPREAD_GAUSS,  0.0,  0.0, 0.0,    0, false, false,  50.0 },
// The same with AP 3, list decoding and averaging, as WSJT-X in a QSO
// {  60,  'A', 50, false, "VE7NX W7PUA CN84",  1000.0, -28.0,  0.0, Q65_SPREAD_GAUSS,  0.0,  0.0, 0.0,    3, true,  true,   50.0 },
// Q65-60A, random messages, 10 Hz Gaussian Doppler spread, Rayleigh fading
// {  60,  'A', 50, false, RANDOM_MESSAGE,      1000.0, -24.0, 10.0, Q65_SPREAD_GAUSS,  0.0,  0.0, 0.0,    0, false, false,  50.0 },
// Q65-30B, every period, 5 Hz spread with -10 Hz offset and 0.2 Hz/s drift
// {  30,  'B', 50, true,  RANDOM_MESSAGE,      1500.0, -20.0,  5.0, Q65_SPREAD_GAUSS,  0.0,-10.0, 0.2,    0, false, false, 100.0 },
// Q65-300A, fixed message, 0.5 Hz Lorentzian spread as in WSJT-X q65sim
// { 300,  'A', 20, true,  "VE7NX W7PUA CN84",  1000.0, -32.0,  0.5, Q65_SPREAD_LORENTZ,0.0,  0.0, 0.0,    0, false, false,  50.0 },
// ---- END OF EXAMPLES

// ---- ACTIVE ENTRIES, run in order.  Edit these.
// A short SNR sweep, Q65-15B, random messages, no fading, every period
   {  15,  'B', 25, true,  RANDOM_MESSAGE,      1000.0, -17.5,  10.0, Q65_SPREAD_GAUSS,  0.0,  0.0, 0.0,    0, false, false,  50.0 },
   {  15,  'B', 25, true,  RANDOM_MESSAGE,      1000.0, -18.0,  10.0, Q65_SPREAD_GAUSS,  0.0,  0.0, 0.0,    0, false, false,  50.0 },
   {  15,  'B', 25, true,  RANDOM_MESSAGE,      1000.0, -18.5,  10.0, Q65_SPREAD_GAUSS,  0.0,  0.0, 0.0,    0, false, false,  50.0 },
   {  15,  'B', 25, true,  RANDOM_MESSAGE,      1000.0, -19.0,  10.0, Q65_SPREAD_GAUSS,  0.0,  0.0, 0.0,    0, false, false,  50.0 },
   {  15,  'B', 25, true,  RANDOM_MESSAGE,      1000.0, -19.5,  10.0, Q65_SPREAD_GAUSS,  0.0,  0.0, 0.0,    0, false, false,  50.0 },
   {  15,  'B', 25, true,  RANDOM_MESSAGE,      1000.0, -20.0,  10.0, Q65_SPREAD_GAUSS,  0.0,  0.0, 0.0,    0, false, false,  50.0 },
   {  15,  'B', 25, true,  RANDOM_MESSAGE,      1000.0, -20.5,  10.0, Q65_SPREAD_GAUSS,  0.0,  0.0, 0.0,    0, false, false,  50.0 },
   {  15,  'B', 25, true,  RANDOM_MESSAGE,      1000.0, -21.0,  10.0, Q65_SPREAD_GAUSS,  0.0,  0.0, 0.0,    0, false, false,  50.0 },
   {  15,  'B', 25, true,  RANDOM_MESSAGE,      1000.0, -21.5,  10.0, Q65_SPREAD_GAUSS,  0.0,  0.0, 0.0,    0, false, false,  50.0 },
   };
