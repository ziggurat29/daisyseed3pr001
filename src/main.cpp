/** tests to validate some PR's to libDaisy
 *
 *  
 */
#include "daisy_seed.h"

#include "tpr0_voltage_scaling_in_boost.h"      // a bug in DaisySeed::Init(true)
#include "tpr1_avoid_qspi_bus_stall.h"          // memory-mapped QSPI wedges system if you touch it wrong
#include "tpr2_correct_sdram_refresh_rate.h"    // SDRAM refresh period too long for chip
#include "tpr3_optimise_sdram_row_timing.h"     // SDRAM row timing is too conservative
#include "tpr4_guard_qspi_stall_line.h"         // MPU fences off the QSPI stall byte
#include "tpr5_sai_stop_order.h"                // SAI stop leaves the slave on at 192 kHz
#include "tpr6_sai_min_clocks_off.h"            // back-to-back audio restart distorts


//-----------------------------------------------------
// Which tests to run.  Each PR's test only passes with that PR's fix in
// libs/libDaisy, so when libs/libDaisy is pinned to a single fix branch, set
// the others to 0.  With all fixes merged (e.g. an integration branch), set
// them all to 1.  Skipped tests do not count toward the LED result, and are
// recorded in g_tprSkipped (bit N = prN skipped) for a debugger to see.
#define TPR_RUN_PR0  0
#define TPR_RUN_PR1  0
#define TPR_RUN_PR2  0
#define TPR_RUN_PR3  0
#define TPR_RUN_PR4  0
#define TPR_RUN_PR5  0
#define TPR_RUN_PR6  1

// pr1 only: 1 = do the stall-byte reads even when FSIZE shows the fix is
// absent, to show the erratum's hang.  Unfixed, the system then wedges and
// needs a reset.  Leave 0 for a pass/fail run.
#define TPR1_DEMONSTRATE_WEDGE  0

// pr6 only: 1 = also check for the distortion itself on an audio loopback
// (OUT1/OUT2 wired to IN1/IN2), about 90 s.  0 = the timing check alone, no
// wiring needed.
#define TPR6_LOOPBACK  0

static constexpr uint32_t kTprSkipped = (TPR_RUN_PR0 ? 0u : 1u << 0)
                                      | (TPR_RUN_PR1 ? 0u : 1u << 1)
                                      | (TPR_RUN_PR2 ? 0u : 1u << 2)
                                      | (TPR_RUN_PR3 ? 0u : 1u << 3)
                                      | (TPR_RUN_PR4 ? 0u : 1u << 4)
                                      | (TPR_RUN_PR5 ? 0u : 1u << 5)
                                      | (TPR_RUN_PR6 ? 0u : 1u << 6);
volatile uint32_t g_tprSkipped;


using namespace daisy;

DaisySeed hardware;



int main()
{
    bool bOk = true;

    hardware.Init(true);    // specifically testing at 480 MHz for pr0; others
                            // are MCU clock speed independent
    g_tprSkipped = kTprSkipped;

#if TPR_RUN_PR0
    //-----------------------------------------------------
    // test a fix to Boost (for 480 MHz operation) whereby the lib attempts to
    // enter VOS0, but doesn't because you need to enable the SYSCFG APB4 clock
    // first to make the overdrive enable work.

    // TL;DR: for 480 MHz you're meant to set VOS0, but we aren't doing that correctly
    bOk &= verify_pr0_voltage_scaling_in_boost();
#endif


#if TPR_RUN_PR2
    //-----------------------------------------------------
    // The SDRAM as configured by libDaisy has a refresh interval for all rows
    // of 168 ms, but the chip's spec is 64 ms max.  Too slow if you respect
    // the datasheet.  It's useful to note that the FMC is on a different PLL,
    // so these timing tweaks work at either MCU clock speed.
    // It's also useful to note that this increase in refresh frequency does
    // have a performance impact of about 3.01%, but don't worry, you're going
    // to get all that back and then some in the following PR.

    // TL;DR: set the FMC COUNT to 761 and be within spec
    bOk &= verify_pr2_correct_sdram_refresh_rate();
#endif


#if TPR_RUN_PR3
    //-----------------------------------------------------
    // The SDRAM as configured by libDaisy has a row timing that is overly
    // conservative and costs performance.
    // As per spec, tRP and tRCD are both 18 ns on the fitted part, which is
    // 2 cycles at the configured 10 ns SDCLK (200 MHz / 2).  libDaisy sets
    // these to 16 and 10.  So you'd think 2,2 is best, but due to a quirk of
    // the FMC, 2,2 is effectively 2,4, so performance is actually best at
    // 2,3!
    // This row timing fix has a dramatic effect (about 2x - 3x throughput) on
    // random scatter memory access, but sequential access hides the benefit
    // behind burst mode.  But the effect is still present there enough to get
    // a 3.1% increase, which then pays for the prior cost of correcting refresh
    // timing.
    // This timing change has been tested at elevated temperature of 80 C with
    // zero errors.

    // TL;DR: set the TRP = 2 and TRCD = 3 and enjoy 2-3 x improvement in random
    // access speed.  It also pays for the prior refresh timing fix.

    // stock provides about 9.9 and 13.2, PR provides about 20.6 and 43.9, so
    // we pick a midpoint for our pass/fail threshold
    SdramThroughput sdrt = verify_pr3_optimise_sdram_row_timing();
    bOk &= ( sdrt.read_MBps >= 14.5f && sdrt.write_MBps >= 24.0f );
#endif


#if TPR_RUN_PR4
    //-----------------------------------------------------
    // Same erratum as pr1, other half of the fix.  Whatever FSIZE says, the
    // last byte of the declared region is the stall byte, and the core can
    // reach it speculatively without any code asking.  So fence off its
    // 32-byte line with an MPU no-access region, at the address FSIZE implies
    // (0x907FFFE0 stock / Daisy bootloader, 0x90FFFFE0 with pr1).  Never
    // touches the stall byte unless the guard is verified present first.
    // Note: with this but without pr1, pr1's test below with
    // TPR1_DEMONSTRATE_WEDGE set reads the stall byte and takes a MemManage
    // (HardFault) rather than wedging.

    // TL;DR: MPU region 15, no access, over the last line FSIZE declares
    bOk &= verify_pr4_guard_qspi_stall_line();
#endif


#if TPR_RUN_PR5
    //-----------------------------------------------------
    // StopAudio() stops SAI1 block A (the master) before block B (its
    // synchronous slave).  A block finishes its frame before it disables, so
    // B, stopped second, waits for a frame end from a master that has already
    // stopped.  Whether it gets one depends on the master's MCKDIV: at 0 or 1
    // (192 kHz on the stock PLL3; 96 kHz too with #733's exact clock) B is
    // left enabled every time, and the next SetAudioSampleRate() hangs in
    // Error_Handler.  Stopping the slave first fixes it.  Never attempts the
    // rate change unless both blocks are verified off first, so an unfixed
    // build fails here rather than hanging.

    // TL;DR: stop the slave SAI block before the master
    bOk &= verify_pr5_sai_stop_order(hardware);
#endif


#if TPR_RUN_PR6
    //-----------------------------------------------------
    // The Seed3's codec (TAC5242) has no MCLK and clocks itself from
    // BCLK/FSYNC.  Nothing keeps the clocks off for any time between
    // StopAudio() and StartAudio().  A restart at the same sample rate with
    // the clocks off about 0.2-0.4 ms (an application doing a little work in
    // between) often comes back distorted, until the next restart.  The fix
    // has SaiHandle keep the clocks off at least 2 ms between a stop and the
    // next start; it costs nothing when the restart comes later than that.
    // Checks the timing always; with TPR6_LOOPBACK set, also the distortion.

    // TL;DR: keep the SAI clocks off at least 2 ms between stop and start
    bOk &= verify_pr6_sai_min_clocks_off(hardware, TPR6_LOOPBACK != 0);
#endif


#if TPR_RUN_PR1
    //-----------------------------------------------------
    // Running this last: with TPR1_DEMONSTRATE_WEDGE set and the fix absent,
    // it locks the chip.  Otherwise it checks FSIZE first and fails cleanly.
    // test a fix to QSPI memory-mapped mode for erratum ES0392 2.7.5 whereby
    // if you access the last byte, not only does the last byte read wrong as
    // 0x00, but if you do that twice you will stall the AXI bus.  From a
    // practical standpoint stalling that bus means the system wedges and
    // requires a reset.
    // the documented fix is to declare the QSPI to be larger than it is, which
    // doesn't really eliminate the problem per se but it moves it out of any
    // address on the physical chip.

    // TL;DR: config QSPI bigger than it is and you won't lock up the system
    bOk &= verify_pr1_avoid_qspi_bus_stall(TPR1_DEMONSTRATE_WEDGE != 0);
#endif


    // ye olde blinky
    uint32_t blinky_half_period_ms = bOk ? 500 : 100;
    while(true)
    {
        hardware.SetLed(true);
        hardware.DelayMs(blinky_half_period_ms);
        hardware.SetLed(false);
        hardware.DelayMs(blinky_half_period_ms);
    }
}

