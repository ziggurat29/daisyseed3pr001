
#ifndef __TPR1_AVOID_QSPI_BUS_STALL_H
#define __TPR1_AVOID_QSPI_BUS_STALL_H 1

#include "daisy_seed.h"

struct Tpr1Result
{
    uint32_t nFsize;     // QUADSPI->DCR.FSIZE in force
    uint32_t nStallAddr; // last byte of the declared region (the stall byte)
    uint32_t nTouched;   // 1 = read the last physical byte twice, 0 = did not
};
extern volatile Tpr1Result g_tpr1;

// Checks FSIZE first and only reads the last physical byte if it is no
// longer the stall byte, so an unfixed build fails here rather than wedging.
// bDemonstrateWedge = true skips that check and does the reads anyway: unfixed,
// the function then never returns (the AXI bus stalls; needs a reset).
bool verify_pr1_avoid_qspi_bus_stall(bool bDemonstrateWedge);

#endif
