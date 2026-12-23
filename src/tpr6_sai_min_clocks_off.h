
#ifndef __TPR6_SAI_MIN_CLOCKS_OFF_H
#define __TPR6_SAI_MIN_CLOCKS_OFF_H 1

#include "daisy_seed.h"

#define TPR6_LOOP_RESTARTS 40

// One loopback restart.  n[ch][] are dB x 10, from a 4096-sample capture of
// each test tone (-12 dBFS) on that input channel:
//   [0] 996 Hz level, dBFS
//   [1] 996 Hz THD (harmonics 2-20, to 20 kHz), dB re the tone
//   [2] 996 Hz THD+N (20 Hz - 20 kHz, unweighted), dB re the tone
//   [3] 996 Hz SNR (THD+N less the harmonics), dB re the tone
//   [4] 9995 Hz level, dBFS
//   [5] 9995 Hz residual (everything but the tone, full band), dB re the tone
//   [6] 19980 Hz level, dBFS
// [4] and [5] decide bad, as before: level outside -14..-10 dBFS, or
// residual above -40 dB.  -32768 = not measured; -32767 in a ratio = no tone
// at all (the input was silent).
struct Tpr6Restart
{
    uint16_t nGapUs;    // work between StopAudio() and StartAudio()
    uint16_t bBad;
    int16_t  n[2][7];
};

struct Tpr6Result
{
    // timing (always run): microseconds from StopAudio() returning to
    // StartAudio() returning, at 48 kHz, over nTrials each
    uint32_t nTrials;
    uint32_t nOffMinUs;     // back to back
    uint32_t nOffMaxUs;
    uint32_t nOffSrMinUs;   // with SetAudioSampleRate() in between
    uint32_t nOffSrMaxUs;
    uint32_t nIdleStartUs;  // StartAudio() alone, 10 ms after a stop (worst)

    // loopback (optional; OUT1/OUT2 wired to IN1/IN2): 48 -> 48 kHz restarts
    // with 100-500 us between stop and start; after each, -12 dBFS tones at
    // about 1, 10 and 20 kHz measured (see Tpr6Restart)
    uint32_t nLoopRestarts; // ~0 = not run
    uint32_t nLoopBad;      // restarts that came back distorted
    int32_t  nWorstLevelDb10;  // lowest tone level seen, dBFS x 10
    int32_t  nWorstResidDb10;  // highest residual re the tone, dB x 10
    uint32_t nBadGapMinUs;     // range of the gaps that gave a bad restart
    uint32_t nBadGapMaxUs;
    Tpr6Restart aRestart[TPR6_LOOP_RESTARTS];
};
extern volatile Tpr6Result g_tpr6;

// bLoopback = true also runs the loopback check (needs the wiring; ~90 s)
bool verify_pr6_sai_min_clocks_off(daisy::DaisySeed &hw, bool bLoopback);

#endif
