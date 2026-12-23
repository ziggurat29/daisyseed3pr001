#include "tpr5_sai_stop_order.h"

using namespace daisy;

// SAI1 block A is the master (TX), block B the synchronous slave (RX).  A
// block being disabled finishes the frame in progress first, so a slave
// disabled after its master's clocks have stopped can wait for a frame end
// that never comes.  libDaisy stops A then B.  When A's MCKDIV is 0 or 1
// (divide by 1: 192 kHz on the stock PLL3, also 96 kHz with #733's exact
// clock) every such stop leaves B enabled, and the next Init() -- e.g. from
// SetAudioSampleRate() -- fails in SAI_Disable and lands in Error_Handler.
// The fix stops the slave first.
//
// Checked here: after StopAudio() at each rate, both blocks read disabled,
// over enough trials with a random phase that the stop lands all over the
// frame (measured unfixed: B stuck on every 192 kHz stop).  Then the real
// thing: 192 kHz -> 48 kHz through SetAudioSampleRate().  Unfixed, that is
// never attempted: a stuck B fails the check first and SAI1 is reset, so this
// test cannot hang the board.

static constexpr uint32_t kTrials     = 20u;
static constexpr uint32_t kNotTried   = 0xFFFFFFFFu;
static constexpr uint32_t kRunMs      = 20u;     // audio running before each stop
static constexpr uint32_t kJitterUs   = 1000u;   // random extra, > 1 frame at any rate

volatile Tpr5Result g_tpr5;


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

static void jitter()
{
    const uint32_t nUs = xorshift() % (kJitterUs + 1u);
    const uint32_t t0  = System::GetUs();
    while ( System::GetUs() - t0 < nUs ) {}
}

// Recover from a stuck block; the next SetAudioSampleRate() rewrites it all.
static void resetSai1()
{
    __HAL_RCC_SAI1_FORCE_RESET();
    __DSB();
    __HAL_RCC_SAI1_RELEASE_RESET();
}

static bool stopTrials(DaisySeed &hw, SaiHandle::Config::SampleRate sr,
                       uint32_t nHz, volatile Tpr5Rate &r)
{
    r.nHz     = nHz;
    r.nMckdiv = kNotTried;
    r.nStuckB = 0u;
    r.nStuckA = 0u;

    for ( uint32_t t = 0; t < kTrials; t++ ) {
        hw.SetAudioSampleRate(sr);
        r.nMckdiv = (SAI1_Block_A->CR1 & SAI_xCR1_MCKDIV) >> SAI_xCR1_MCKDIV_Pos;
        hw.StartAudio(silence);
        System::Delay(kRunMs);
        jitter();

        hw.StopAudio();

        const bool bB = 0u != (SAI1_Block_B->CR1 & SAI_xCR1_SAIEN);
        const bool bA = 0u != (SAI1_Block_A->CR1 & SAI_xCR1_SAIEN);
        r.nStuckB += bB ? 1u : 0u;
        r.nStuckA += bA ? 1u : 0u;
        if ( bA || bB ) {
            resetSai1();
        }
    }
    return 0u == r.nStuckB && 0u == r.nStuckA;
}


bool verify_pr5_sai_stop_order(DaisySeed &hw)
{
    g_tpr5.nTrials   = kTrials;
    g_tpr5.nSwitched = kNotTried;

    bool bOk = true;
    bOk &= stopTrials(hw, SaiHandle::Config::SampleRate::SAI_192KHZ, 192000u, g_tpr5.rate[0]);
    bOk &= stopTrials(hw, SaiHandle::Config::SampleRate::SAI_96KHZ, 96000u, g_tpr5.rate[1]);

    if ( bOk ) {
        // Leave 192 kHz the way an application would.  Only reached when no
        // stop left a block enabled, so a hang here is still a failure, but
        // not one this test expects to see.
        hw.SetAudioSampleRate(SaiHandle::Config::SampleRate::SAI_192KHZ);
        hw.StartAudio(silence);
        System::Delay(kRunMs);
        hw.StopAudio();
        const bool bStuck = 0u != (SAI1_Block_B->CR1 & SAI_xCR1_SAIEN)
                            || 0u != (SAI1_Block_A->CR1 & SAI_xCR1_SAIEN);
        if ( bStuck ) {
            resetSai1();
            g_tpr5.nSwitched = 0u;
            bOk = false;
        } else {
            hw.SetAudioSampleRate(SaiHandle::Config::SampleRate::SAI_48KHZ);
            g_tpr5.nSwitched = 1u;
        }
    } else {
        // a stuck stop was reset above; put the stock rate back
        hw.SetAudioSampleRate(SaiHandle::Config::SampleRate::SAI_48KHZ);
    }

    return bOk;
}
