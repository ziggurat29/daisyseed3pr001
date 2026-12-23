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




using namespace daisy;

DaisySeed hardware;



int main()
{
    bool bOk = true;

    hardware.Init(true);    // specifically testing at 480 MHz for pr0; others
                            // are MCU clock speed independent

    //-----------------------------------------------------
    // test a fix to Boost (for 480 MHz operation) whereby the lib attempts to
    // enter VOS0, but doesn't because you need to enable the SYSCFG APB4 clock
    // first to make the overdrive enable work.

    // TL;DR: for 480 MHz you're meant to set VOS0, but we aren't doing that correctly
    bOk &= verify_pr0_voltage_scaling_in_boost();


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


    //-----------------------------------------------------
    // Same erratum as pr1, other half of the fix.  Whatever FSIZE says, the
    // last byte of the declared region is the stall byte, and the core can
    // reach it speculatively without any code asking.  So fence off its
    // 32-byte line with an MPU no-access region, at the address FSIZE implies
    // (0x907FFFE0 stock / Daisy bootloader, 0x90FFFFE0 with pr1).  Never
    // touches the stall byte unless the guard is verified present first.
    // Note: with this but without pr1, pr1's test below reads the stall byte
    // and now takes a MemManage (HardFault) rather than wedging.  Either way
    // it stops; that is pr1's failure to report, not this one's.

    // TL;DR: MPU region 15, no access, over the last line FSIZE declares
    bOk &= verify_pr4_guard_qspi_stall_line();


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


    //-----------------------------------------------------
    // XXX running this last since until it's fixed, it locks the chip
    // test a fix to QSPI memory-mapped mode for erratum ES0392 2.7.5 whereby
    // if you access the last byte, not only does the last byte read wrong as
    // 0x00, but if you do that twice you will stall the AXI bus.  From a
    // practical standpoint stalling that bus means the system wedges and
    // requires a reset.
    // the documented fix is to declare the QSPI to be larger than it is, which
    // doesn't really eliminate the problem per se but it moves it out of any
    // address on the physical chip.

    // TL;DR: config QSPI bigger than it is and you won't lock up the system
    bOk &= verify_pr1_avoid_qspi_bus_stall();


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

