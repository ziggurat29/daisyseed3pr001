
#include "tpr3_optimise_sdram_row_timing.h"

// Scattered 32-bit accesses that open a new SDRAM row every time, so each one
// pays tRP + tRCD.  Row = 2 KB; a stride of 2 KB + one 32-byte cache line
// changes row AND line on every access, so no read can hit a line filled
// earlier.  Stays in bank 0 (arena well under the 16 MB bank stride).
// SDRAM MPU region is write-back no-write-allocate: each store is one bus
// write, each load miss is one line fill.  Prior measurement (t3), per access:
//   read   403 ns ( 9.9 MB/s) stock,  191 ns (20.9 MB/s) fixed
//   write  302 ns (13.3 MB/s) stock,   90 ns (44.3 MB/s) fixed
static constexpr uint32_t kArenaWords  = 256u * 1024u;          // 1 MiB
static constexpr uint32_t kStrideWords = (2048u + 32u) / 4u;    // 520
static constexpr uint32_t kAccesses    = 8192u;                 // < 32768-access period, so no repeats
static constexpr uint32_t kPasses      = 4u;                    // take the best

static uint32_t s_arArena[kArenaWords] DSY_SDRAM_BSS __attribute__((aligned(2048)));

uint32_t        g_nSdramSink;       // consume the reads so -O2 keeps them
SdramThroughput g_sdramThroughput;  // for the debugger

static uint32_t timePass(bool bWrite) {
    volatile uint32_t *const p = s_arArena;
    uint32_t idx = 0u, nSum = 0u;

    SCB_CleanInvalidateDCache();        // nothing of the arena resident
    const uint32_t prim = __get_PRIMASK();
    __disable_irq();
    const uint32_t t0 = DWT->CYCCNT;
    if ( bWrite ) {
        for ( uint32_t k = 0u; k < kAccesses; ++k ) {
            p[idx] = k;
            idx = (idx + kStrideWords) & (kArenaWords - 1u);
        }
        __DSB();                        // drain the posted writes
    } else {
        for ( uint32_t k = 0u; k < kAccesses; ++k ) {
            nSum += p[idx];
            idx = (idx + kStrideWords) & (kArenaWords - 1u);
        }
    }
    const uint32_t nCycles = DWT->CYCCNT - t0;
    __set_PRIMASK(prim);

    g_nSdramSink += nSum;
    return nCycles;
}

static float toMBps(uint32_t nCycles) {
    return (4.0f * kAccesses) * ((float)SystemCoreClock / (float)nCycles) / 1.0e6f;
}

SdramThroughput verify_pr3_optimise_sdram_row_timing() {
    CoreDebug->DEMCR |= CoreDebug_DEMCR_TRCENA_Msk;
    DWT->LAR = 0xC5ACCE55u;
    DWT->CTRL |= DWT_CTRL_CYCCNTENA_Msk;

    uint32_t nBestRead = UINT32_MAX, nBestWrite = UINT32_MAX;
    for ( uint32_t i = 0u; i < kPasses; ++i ) {
        const uint32_t w = timePass(true);
        const uint32_t r = timePass(false);
        if ( w < nBestWrite ) nBestWrite = w;
        if ( r < nBestRead )  nBestRead  = r;
    }

    g_sdramThroughput = SdramThroughput { toMBps(nBestRead), toMBps(nBestWrite) };
    return g_sdramThroughput;
}
