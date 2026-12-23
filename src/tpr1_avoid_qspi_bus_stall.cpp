
#include "tpr1_avoid_qspi_bus_stall.h"

// ES0392 2.7.5: a second read reaching the last byte of the declared QSPI
// region stalls the AXI bus; the transaction after it never completes.
// Stock, FSIZE 22 declares 8 MiB, so the stall byte is 0x907FFFFF, the last
// byte of the physical part.  Fixed, FSIZE 23 declares 16 MiB, so the stall
// byte moves to 0x90FFFFFF, past the part, and 0x907FFFFF is an ordinary byte.
//
// So the fix is visible in DCR.FSIZE before touching anything.  If the stall
// byte is still on the part, report failure without the reads; otherwise read
// the last physical byte twice and then the next transaction, to prove it.
// (bDemonstrateWedge does the reads regardless, to show the hang.)
static constexpr uint32_t kQspiBase     = 0x90000000u;
static constexpr uint32_t kQspiLastByte = kQspiBase + 0x00800000u - 1u;  // 8 MiB part
static constexpr uint32_t kLineSize     = 32u;
static constexpr uint32_t kQspiLastLine = kQspiLastByte & ~(kLineSize - 1u);

volatile Tpr1Result g_tpr1;
uint32_t g_nQspiSink;   // consume the reads so -O2 keeps them

bool verify_pr1_avoid_qspi_bus_stall(bool bDemonstrateWedge) {
    const uint32_t nFsize = (QUADSPI->DCR & QUADSPI_DCR_FSIZE_Msk) >> QUADSPI_DCR_FSIZE_Pos;
    const uint32_t nStall = kQspiBase + (1u << (nFsize + 1u)) - 1u;

    g_tpr1.nFsize     = nFsize;
    g_tpr1.nStallAddr = nStall;
    g_tpr1.nTouched   = 0u;

    // stall byte still on the physical part: unfixed, so don't touch it
    if ( nStall <= kQspiLastByte && !bDemonstrateWedge ) {
        return false;
    }

    uint32_t nSum = 0u;

    // touch me once, shame on you, touch me twice, shame on me;
    // invalidate first so each read is a real line fill
    for ( uint32_t i = 0u; i < 2u; ++i ) {
        SCB_InvalidateDCache_by_Addr((void *)kQspiLastLine, (int32_t)kLineSize);
        nSum += *(volatile const uint8_t *)kQspiLastByte;
    }

    // the victim: any following QSPI transaction
    SCB_InvalidateDCache_by_Addr((void *)kQspiBase, (int32_t)kLineSize);
    nSum += *(volatile const uint8_t *)kQspiBase;

    g_nQspiSink     = nSum;
    g_tpr1.nTouched = 1u;
    return nStall > kQspiLastByte;  // got here, and the stall byte is off the part
}
