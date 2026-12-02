/*
 * Q65StatisticsPlan.h    Test plan for Q65TransmitStatistics.ino
 *
 * This file is the only thing that needs to be edited to set up a test
 * run.  It holds a few run-wide settings and the array testPlan[].  Each
 * entry of testPlan[] is one test: a number of transmissions, all with
 * the same settings.  The entries are run in order, one after the other.
 *
 * HOW TO RUN A TEST
 *  1 - Edit this file and upload the INO.  At startup it checks the plan
 *      and prints the schedule: the start and end time of each entry.
 *  2 - Set WSJT-X (the receiver under test) to Q65 with the same T/R
 *      period and submode.  For the fixed message, set My Call and
 *      DX Call to the two calls of that message if AP decoding is wanted.
 *      WSJT-X should only receive, so it can decode every T/R period.
 *  3 - Press '=' in the Serial Monitor at the top of a UTC minute that is
 *      a multiple of 10 (hh:00, hh:10, hh:20 ...).  That lines up the
 *      period boundaries for every T/R period, including 120 and 300 s.
 *      The run starts.
 *  4 - Save the Serial Monitor output.  Each transmission prints one line
 *      that starts with "TX", giving the T/R period start time and the
 *      message sent.  Compare these with the WSJT-X ALL.TXT file, which
 *      logs each decode with the same period start time.
 *
 * RUN-WIDE SETTINGS
 *  clockZeroUTC_hour, clockZeroUTC_min  The UTC time at which '=' will be
 *      pressed.  The TX lines then print UTC times that match ALL.TXT.
 *      Set clockZeroUTC_hour to -1 to print only the time since '='.
 *  randomSeedQ65  Seed for the random messages and the fading.  The same
 *      seed gives the same sequence of messages and fading on every run.
 *      (The added noise is not controlled by this seed.)
 *
 * testPlan[] ENTRIES, in order:
 *  startTime_min  Earliest start, minutes after '='.  The entry starts
 *                 at the first T/R period at or after this time, and not
 *                 before the previous entry has finished.  0 means start
 *                 as soon as the previous entry is done.
 *  period_s       T/R period, 15, 30, 60, 120 or 300 s.
 *  submode        'A' to 'E'.
 *  nTx            Number of transmissions, 1 or more.
 *  everyPeriod    false: transmit in even periods only, as in a QSO
 *                 (one transmission every 2 periods).
 *                 true: transmit in every period, twice as fast.  Use
 *                 this only if the WSJT-X averaging/AP behavior being
 *                 tested does not depend on it.
 *  message        A fixed message, such as "VE7NX W7PUA CN84", sent in
 *                 every transmission.  This tests the ability of the
 *                 decoder to use information collected over many
 *                 transmissions.  Or RANDOM_MESSAGE, which sends a new
 *                 message each transmission: two random 5-character
 *                 calls from Canada, the USA or Mexico and a random
 *                 4-character grid, such as "XE2KQ WB4TJ FK47".  The grid
 *                 need not match the call areas.
 *  f0_Hz          Sync tone frequency, Hz, as the WSJT-X Tx frequency.
 *  snr_dB         SNR in 2500 Hz, -45 to 0 dB.  With fading, the average.
 *  spread_Hz      Doppler spread, Hz, 0 to 50.  0 is no fading.
 *  shape          Q65_SPREAD_GAUSS or Q65_SPREAD_LORENTZ (WSJT-X q65sim).
 *  ricianK        Rician K factor.  0 is pure Rayleigh fading.
 *  offset_Hz      Doppler offset of the whole signal, Hz.
 *  drift_HzPerSec Doppler drift during each transmission, Hz/s.
 *
 * Run time: an entry with everyPeriod false takes 2*nTx*period_s, so
 * 50 transmissions of Q65-60 take 100 minutes, and of Q65-300, 8.3 hours.
 *
 * EDITING THE PLAN
 * Below the array headings is a set of example entries, each commented
 * out with //.  These are kept for reference.  To use one, copy its line
 * into the active part of the array (below the examples), remove the //
 * and change the values as needed.  End every entry with a comma, even
 * the last one, so lines can be added or removed freely.  At least one
 * active entry is needed.  The original of this file, with its
 * examples, is in the OpenAudio_ArduinoLibrary on GitHub.
 */

// UTC time when '=' will be pressed.  Hour -1 for time since '=' only.
const int clockZeroUTC_hour = -1;
const int clockZeroUTC_min  =  0;

const uint32_t randomSeedQ65 = 12345;

Q65StatTest testPlan[] = {
//  start  period  sub- nTx  every    message               f0      SNR   spread  shape             K     offset  drift
//  min    s       mode      Period                         Hz      dB    Hz                              Hz      Hz/s

// ---- EXAMPLES, for reference.  Copy a line below the examples and remove the // to use it.
// Q65-60A, fixed message, no fading, near the decode threshold
// {  0,    60,    'A', 50,  false,  "VE7NX W7PUA CN84",   1000.0, -26.0,  0.0, Q65_SPREAD_GAUSS, 0.0,   0.0,  0.0  },
// Q65-60A, random messages, 10 Hz Gaussian Doppler spread, Rayleigh fading
// {  0,    60,    'A', 50,  false,  RANDOM_MESSAGE,       1000.0, -24.0, 10.0, Q65_SPREAD_GAUSS, 0.0,   0.0,  0.0  },
// Q65-30B, random messages, starting no earlier than 4 hours after '=',
//     every period, 5 Hz spread with -10 Hz offset and 0.2 Hz/s drift
// { 240,   30,    'B', 50,  true,   RANDOM_MESSAGE,       1500.0, -20.0,  5.0, Q65_SPREAD_GAUSS, 0.0, -10.0,  0.2  },
// Q65-300A, fixed message, 0.5 Hz Lorentzian spread as in WSJT-X q65sim
// {  0,   300,    'A', 20,  true,   "VE7NX W7PUA CN84",   1000.0, -32.0,  0.5, Q65_SPREAD_LORENTZ, 0.0, 0.0,  0.0  },
// ---- END OF EXAMPLES

// ---- ACTIVE ENTRIES, run in order.  Edit these.
   {  0,    15,    'B', 5,  false,  "VE7NX W7PUA CN84",   1000.0, -6.0,  0.0, Q65_SPREAD_GAUSS, 0.0,   0.0,  0.0  },
   {  0,    15,    'B', 5,  false,  RANDOM_MESSAGE,       1000.0, -6.0, 10.0, Q65_SPREAD_GAUSS, 0.0,   0.0,  0.0  },
   };
