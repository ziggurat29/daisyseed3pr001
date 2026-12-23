#include "tpr6_sai_min_clocks_off.h"

#include <math.h>

using namespace daisy;

// The Seed3's TAC5242 has no MCLK; it clocks itself from BCLK/FSYNC, powering
// down when they stop and back up when they return.  Nothing in libDaisy
// keeps the clocks off for any time between StopAudio() and StartAudio()
// (measured here: 2-8 us).  A restart at the same sample rate after the
// clocks have been off about 0.2-0.4 ms often comes back distorted (wrong
// gain vs. frequency and broadband noise, or a flat -6 dB with harmonics),
// and stays that way until the next restart.  Shorter or longer gaps, and
// restarts that change the rate, come back fine.  So a plain
// StopAudio()/StartAudio() is safe only while nothing between them takes a
// few hundred microseconds.  The fix keeps the clocks off at least 2 ms
// between a stop and the next start, inside SaiHandle.
//
// Checked here, timing (no wiring needed): the time from StopAudio()
// returning (clocks stopped) to StartAudio() returning (clocks running) is at
// least 2 ms back to back, with or without SetAudioSampleRate() in between,
// and not much more.  It is an upper bound on the clocks-off time by the few
// us StartAudio() spends after enabling the blocks; unfixed it is well under
// 1 ms.  And a start well after a stop is not delayed.
//
// Optionally, the distortion itself, on a loopback: 48 kHz -> 48 kHz restarts
// with a random 100-500 us of work between StopAudio() and StartAudio().
// After each, -12 dBFS tones go out and the input is captured: at 1 kHz for
// THD, THD+N and SNR (FFT, 20 Hz - 20 kHz), at 10 kHz for level and residual
// (which decide bad, as in the runs below), and at 20 kHz for level.  Every
// restart's figures are kept in g_tpr6.aRestart[].
// Measured 2026-12-23 with a 0-1 ms gap: unfixed 8 of 60 bad, all with gaps
// of 182-371 us; fixed 0 of 60.  (Alternating 48/96 kHz instead: 0 of 200
// unfixed.)  The narrower gap here makes many unfixed restarts land in that
// window, so 40 of them all coming back clean by chance is very unlikely.
// As this test stands: unfixed 18 of 40 bad (gaps 104-369 us), fixed 0 of 40.
// Medians at 1 kHz, good restarts vs bad: THD -91.5 vs -26.2 dB, THD+N -84.1
// vs -19.2 dB, SNR 85.1 vs 20.6 dB (all re the -12 dBFS tone); levels at
// 1/10/20 kHz -12.2 dBFS flat vs -15.9/-21.8/-22.4.

static constexpr uint32_t kTimingTrials   = 10u;
static constexpr uint32_t kRunMs          = 20u;     // audio running before each stop
static constexpr uint32_t kMinOffUs       = 2000u;   // the fix's minimum
static constexpr uint32_t kMaxOffUs       = 2500u;   // and it costs no more than about that
static constexpr uint32_t kIdleGapMs      = 10u;
static constexpr uint32_t kMaxIdleStartUs = 1000u;

static constexpr uint32_t kLoopRestarts = TPR6_LOOP_RESTARTS;
static constexpr uint32_t kSettleMs     = 1500u;     // codec restart transient
static constexpr uint32_t kToneMs       = 200u;      // after changing the tone
static constexpr uint32_t kN            = 4096u;     // capture length, power of two
static constexpr float    kAmpl         = 0.2512f;   // -12 dBFS
// tones as cycles per kN samples (odd, on an FFT bin): at 48 kHz,
// 85 = 996.1 Hz, 853 = 9995.1 Hz, 1705 = 19980.5 Hz
static constexpr uint32_t kK1k          = 85u;
static constexpr uint32_t kK10k         = 853u;
static constexpr uint32_t kK20k         = 1705u;
static constexpr uint32_t kBinLo        = 2u;        // 23 Hz: band for THD+N / SNR
static constexpr uint32_t kBinHi        = 1706u;     // 19992 Hz
static constexpr float    kLevelLoDb    = -14.0f;    // good: about -12 dBFS
static constexpr float    kLevelHiDb    = -10.0f;
static constexpr float    kResidMaxDb   = -40.0f;    // good: far below; bad: about -20
static constexpr uint32_t kCaptureMs    = 1000u;     // timeout
static constexpr uint32_t kGapMinUs     = 100u;      // random gap after StopAudio()
static constexpr uint32_t kGapMaxUs     = 500u;

volatile Tpr6Result g_tpr6;


static void silence(AudioHandle::InputBuffer  in,
                    AudioHandle::OutputBuffer out,
                    size_t                    size)
{
    (void)in;
    for ( size_t i = 0; i < size; i++ ) {
        out[0][i] = 0.0f;
        out[1][i] = 0.0f;
    }
}

static uint32_t xorshift()
{
    static uint32_t s = 0x12345678u;
    s ^= s << 13;
    s ^= s >> 17;
    s ^= s << 5;
    return s;
}

// microseconds from StopAudio() returning to StartAudio() returning
static uint32_t restartUs(DaisySeed &hw, bool bSetRate)
{
    hw.StartAudio(silence);
    System::Delay(kRunMs);
    hw.StopAudio();
    const uint32_t t0 = System::GetUs();
    if ( bSetRate ) {
        hw.SetAudioSampleRate(SaiHandle::Config::SampleRate::SAI_48KHZ);
    }
    hw.StartAudio(silence);
    const uint32_t t1 = System::GetUs();
    hw.StopAudio();
    return t1 - t0;
}

static uint32_t idleStartUs(DaisySeed &hw)
{
    hw.StartAudio(silence);
    System::Delay(kRunMs);
    hw.StopAudio();
    System::Delay(kIdleGapMs);
    const uint32_t t0 = System::GetUs();
    hw.StartAudio(silence);
    const uint32_t t1 = System::GetUs();
    hw.StopAudio();
    return t1 - t0;
}

static bool timing(DaisySeed &hw)
{
    hw.SetAudioSampleRate(SaiHandle::Config::SampleRate::SAI_48KHZ);

    g_tpr6.nTrials      = kTimingTrials;
    g_tpr6.nOffMinUs    = 0xFFFFFFFFu;
    g_tpr6.nOffMaxUs    = 0u;
    g_tpr6.nOffSrMinUs  = 0xFFFFFFFFu;
    g_tpr6.nOffSrMaxUs  = 0u;
    g_tpr6.nIdleStartUs = 0u;

    for ( uint32_t t = 0; t < kTimingTrials; t++ ) {
        const uint32_t nOff = restartUs(hw, false);
        if ( nOff < g_tpr6.nOffMinUs ) g_tpr6.nOffMinUs = nOff;
        if ( nOff > g_tpr6.nOffMaxUs ) g_tpr6.nOffMaxUs = nOff;

        const uint32_t nOffSr = restartUs(hw, true);
        if ( nOffSr < g_tpr6.nOffSrMinUs ) g_tpr6.nOffSrMinUs = nOffSr;
        if ( nOffSr > g_tpr6.nOffSrMaxUs ) g_tpr6.nOffSrMaxUs = nOffSr;

        const uint32_t nIdle = idleStartUs(hw);
        if ( nIdle > g_tpr6.nIdleStartUs ) g_tpr6.nIdleStartUs = nIdle;
    }

    // with SetAudioSampleRate() between, the re-init's own time counts toward
    // the minimum, so only the lower bound applies
    return g_tpr6.nOffMinUs >= kMinOffUs && g_tpr6.nOffMaxUs <= kMaxOffUs
           && g_tpr6.nOffSrMinUs >= kMinOffUs
           && g_tpr6.nIdleStartUs <= kMaxIdleStartUs;
}


//-----------------------------------------------------
// loopback

static float             s_cap[2][kN];
static volatile uint32_t s_k;       // tone: cycles per kN samples
static volatile uint32_t s_n;       // output sample counter
static volatile uint32_t s_pos;     // capture position
static volatile bool     s_capture;

static void tone(AudioHandle::InputBuffer  in,
                 AudioHandle::OutputBuffer out,
                 size_t                    size)
{
    const uint32_t k = s_k;
    uint32_t       n = s_n;
    uint32_t       p = s_pos;
    const bool     c = s_capture;
    for ( size_t i = 0; i < size; i++, n++ ) {
        const float s = kAmpl * sinf(6.2831853f * (float)((k * n) & (kN - 1u)) / (float)kN);
        out[0][i] = s;
        out[1][i] = s;
        if ( c && p < kN ) {
            s_cap[0][p] = in[0][i];
            s_cap[1][p] = in[1][i];
            p++;
        }
    }
    s_n   = n;
    s_pos = p;
}

// Fit a sine at bin k (amplitude and phase free; the loop delay is unknown)
// and compare what is left over to it.
static void fitTone(const float *x, uint32_t k, float &levelDb, float &residDb)
{
    double mean = 0.0;
    for ( uint32_t n = 0; n < kN; n++ ) {
        mean += x[n];
    }
    mean /= kN;

    double re = 0.0, im = 0.0;
    for ( uint32_t n = 0; n < kN; n++ ) {
        const double ph = 6.283185307179586 * (double)((k * n) & (kN - 1u)) / kN;
        re += (x[n] - mean) * cos(ph);
        im += (x[n] - mean) * sin(ph);
    }
    re *= 2.0 / kN;
    im *= 2.0 / kN;

    double e = 0.0;
    for ( uint32_t n = 0; n < kN; n++ ) {
        const double ph = 6.283185307179586 * (double)((k * n) & (kN - 1u)) / kN;
        const double d  = x[n] - mean - (re * cos(ph) + im * sin(ph));
        e += d * d;
    }
    const double a2 = re * re + im * im;    // amplitude squared
    levelDb = (float)(10.0 * log10(a2 + 1e-30));
    residDb = (float)(10.0 * log10((e / kN) / (a2 / 2.0 + 1e-30) + 1e-30));
}

// In-place radix-2 FFT, kN points.
static float s_re[kN];
static float s_im[kN];
static float s_cos[kN / 2u];
static float s_sin[kN / 2u];

static void fft()
{
    for ( uint32_t i = 1, j = 0; i < kN; i++ ) {
        uint32_t bit = kN >> 1;
        for ( ; j & bit; bit >>= 1 ) {
            j ^= bit;
        }
        j ^= bit;
        if ( i < j ) {
            float t = s_re[i]; s_re[i] = s_re[j]; s_re[j] = t;
            t = s_im[i]; s_im[i] = s_im[j]; s_im[j] = t;
        }
    }
    for ( uint32_t len = 2; len <= kN; len <<= 1 ) {
        const uint32_t step = kN / len;
        for ( uint32_t i = 0; i < kN; i += len ) {
            for ( uint32_t j = 0; j < len / 2u; j++ ) {
                const float wr = s_cos[j * step];
                const float wi = -s_sin[j * step];
                const uint32_t a = i + j, b = a + len / 2u;
                const float xr = s_re[b] * wr - s_im[b] * wi;
                const float xi = s_re[b] * wi + s_im[b] * wr;
                s_re[b] = s_re[a] - xr;
                s_im[b] = s_im[a] - xi;
                s_re[a] += xr;
                s_im[a] += xi;
            }
        }
    }
}

static constexpr int16_t kSilent = -32767;  // in place of a ratio: no tone

static int16_t db10(double ratio)
{
    return (int16_t)lround(100.0 * log10(ratio + 1e-30));
}

// THD, THD+N and SNR of a capture of a tone at bin k.  The tone is exactly on
// a bin and the DAC and ADC share a clock, so no window: each component falls
// in its own bin.
static void distortion(const float *x, uint32_t k, int16_t *out)
{
    for ( uint32_t n = 0; n < kN; n++ ) {
        s_re[n] = x[n];
        s_im[n] = 0.0f;
    }
    fft();
    double p1 = 0.0, ph = 0.0, pBand = 0.0;
    for ( uint32_t b = kBinLo; b <= kBinHi; b++ ) {
        const double p = (double)s_re[b] * s_re[b] + (double)s_im[b] * s_im[b];
        pBand += p;
        if ( b == k ) {
            p1 = p;
        } else if ( b % k == 0u && b / k <= 20u ) {
            ph += p;
        }
    }
    // amplitude^2 = 4 |X_k|^2 / N^2
    out[0] = db10(4.0 * p1 / ((double)kN * kN));
    if ( out[0] < -1500 ) {     // no tone at all: no ratios to take
        out[1] = out[2] = out[3] = kSilent;
        return;
    }
    out[1] = db10(ph / (p1 + 1e-30));
    out[2] = db10((pBand - p1) / (p1 + 1e-30));
    out[3] = db10((p1 + 1e-30) / (pBand - p1 - ph + 1e-30));
}

static bool capture()
{
    s_pos     = 0u;
    s_capture = true;
    const uint32_t t0 = System::GetNow();
    while ( s_pos < kN && System::GetNow() - t0 < kCaptureMs ) {}
    s_capture = false;
    return s_pos >= kN;
}

static bool loopback(DaisySeed &hw)
{
    // same rate every time: a restart that changes the rate comes back fine
    const SaiHandle::Config::SampleRate kSr = SaiHandle::Config::SampleRate::SAI_48KHZ;

    for ( uint32_t i = 0; i < kN / 2u; i++ ) {
        const double ph = 6.283185307179586 * i / kN;
        s_cos[i] = (float)cos(ph);
        s_sin[i] = (float)sin(ph);
    }

    g_tpr6.nLoopRestarts   = 0u;
    g_tpr6.nLoopBad        = 0u;
    g_tpr6.nWorstLevelDb10 = 1000;
    g_tpr6.nWorstResidDb10 = -1000;
    g_tpr6.nBadGapMinUs    = 0xFFFFFFFFu;
    g_tpr6.nBadGapMaxUs    = 0u;

    s_capture = false;
    hw.SetAudioSampleRate(kSr);
    s_k = kK1k;
    s_n = 0u;
    hw.StartAudio(tone);
    System::Delay(kRunMs);

    for ( uint32_t t = 0; t < kLoopRestarts; t++ ) {
        volatile Tpr6Restart &r = g_tpr6.aRestart[t];
        for ( int ch = 0; ch < 2; ch++ ) {
            for ( int m = 0; m < 7; m++ ) {
                r.n[ch][m] = -32768;    // not measured
            }
        }

        // a few hundred us of work between stop and start, as an application
        // reconfiguring something would
        const uint32_t nGapUs = kGapMinUs + xorshift() % (kGapMaxUs - kGapMinUs + 1u);
        hw.StopAudio();
        const uint32_t tg = System::GetUs();
        while ( System::GetUs() - tg < nGapUs ) {}
        hw.SetAudioSampleRate(kSr);
        s_k = kK1k;
        s_n = 0u;
        hw.StartAudio(tone);
        System::Delay(kSettleMs);
        r.nGapUs = (uint16_t)nGapUs;

        // 1 kHz: THD, THD+N, SNR
        bool bBad = !capture();
        for ( int ch = 0; ch < 2 && !bBad; ch++ ) {
            int16_t d[4];
            distortion(s_cap[ch], kK1k, d);
            for ( int m = 0; m < 4; m++ ) {
                r.n[ch][m] = d[m];
            }
        }

        // 10 kHz: level and residual, which decide bad as before
        s_k = kK10k;
        System::Delay(kToneMs);
        const bool bCap10k = capture();
        bBad |= !bCap10k;
        for ( int ch = 0; ch < 2 && bCap10k; ch++ ) {
            float levelDb, residDb;
            fitTone(s_cap[ch], kK10k, levelDb, residDb);
            const int32_t l10 = (int32_t)lroundf(levelDb * 10.0f);
            const int32_t r10 = (int32_t)lroundf(residDb * 10.0f);
            r.n[ch][4] = (int16_t)l10;
            r.n[ch][5] = l10 < -1500 ? kSilent : (int16_t)r10;
            if ( l10 < g_tpr6.nWorstLevelDb10 ) g_tpr6.nWorstLevelDb10 = l10;
            if ( r10 > g_tpr6.nWorstResidDb10 ) g_tpr6.nWorstResidDb10 = r10;
            bBad |= levelDb < kLevelLoDb || levelDb > kLevelHiDb || residDb > kResidMaxDb;
        }

        // 20 kHz: level, for the frequency response
        s_k = kK20k;
        System::Delay(kToneMs);
        if ( capture() ) {
            for ( int ch = 0; ch < 2; ch++ ) {
                float levelDb, residDb;
                fitTone(s_cap[ch], kK20k, levelDb, residDb);
                r.n[ch][6] = (int16_t)lroundf(levelDb * 10.0f);
            }
        }
        s_k = kK1k;

        r.bBad = bBad ? 1u : 0u;
        if ( bBad ) {
            g_tpr6.nLoopBad++;
            if ( nGapUs < g_tpr6.nBadGapMinUs ) g_tpr6.nBadGapMinUs = nGapUs;
            if ( nGapUs > g_tpr6.nBadGapMaxUs ) g_tpr6.nBadGapMaxUs = nGapUs;
        }
        g_tpr6.nLoopRestarts = t + 1u;
    }

    hw.StopAudio();
    return 0u == g_tpr6.nLoopBad;
}


bool verify_pr6_sai_min_clocks_off(DaisySeed &hw, bool bLoopback)
{
    g_tpr6.nLoopRestarts = 0xFFFFFFFFu;

    bool bOk = timing(hw);
    if ( bLoopback ) {
        bOk &= loopback(hw);
    }

    hw.SetAudioSampleRate(SaiHandle::Config::SampleRate::SAI_48KHZ);
    return bOk;
}
