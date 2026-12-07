#ifndef __TPR4_GUARD_QSPI_STALL_LINE_H
#define __TPR4_GUARD_QSPI_STALL_LINE_H 1

#include "daisy_seed.h"

// What was seen, for reading back with the debugger.
struct Tpr4Result {
    uint32_t nFsize;     // QUADSPI->DCR.FSIZE in force
    uint32_t nLine;      // the last 32 bytes of the declared region
    uint32_t nRbar;      // MPU region 15
    uint32_t nRasr;
    uint32_t nMpuCtrl;
    uint32_t nTrigger;   // 0 = read without fault, 1 = MemManage, ~0 = not tried
    uint32_t nCfsr;
    uint32_t nMmfar;
    uint32_t nBelow;     // 0 = the word below the guard read without fault
};

extern volatile Tpr4Result g_tpr4;

// true if the stall line is fenced off by the MPU, and only that line
bool verify_pr4_guard_qspi_stall_line();

#endif
