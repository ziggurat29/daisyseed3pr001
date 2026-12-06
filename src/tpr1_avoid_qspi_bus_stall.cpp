
#include "tpr1_avoid_qspi_bus_stall.h"

// ES0392 2.7.5: a second read reaching the last byte of the declared QSPI
// region stalls the AXI bus; the transaction after it never completes.
// Unfixed, this function never returns (LED stops).  Fixed, the declared
// region is 16 MiB so 0x907FFFFF is an ordinary byte.
static constexpr uint32_t kQspiBase     = 0x90000000u;
static constexpr uint32_t kQspiLastByte = kQspiBase + 0x00800000u - 1u;  // 8 MiB part
static constexpr uint32_t kLineSize     = 32u;
static constexpr uint32_t kQspiLastLine = kQspiLastByte & ~(kLineSize - 1u);

uint32_t g_nQspiSink;   // consume the reads so -O2 keeps them

bool verify_pr1_avoid_qspi_bus_stall() {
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

    g_nQspiSink = nSum;
    return true;    // got here, so not wedged
}
