#include "tpr4_guard_qspi_stall_line.h"

// ES0392 2.7.5: two reads reaching the last byte of the QSPI region declared
// by DCR.FSIZE stall the AXI bus until reset.  The core can make such reads
// speculatively, without any instruction asking for them, so the fix is an
// MPU no-access region over that last 32-byte line.  Wherever FSIZE puts it:
// 0x907FFFE0 with the exact size (22, stock and the Daisy bootloader),
// 0x90FFFFE0 with the one-size-up size (23, the pr1 fix).
//
// Checked here: MPU region 15 covers exactly that line, a read of the stall
// byte raises MemManage instead of reaching the bus, and the word just below
// the line still reads normally.  Unfixed, the stall byte is never read: the
// register check fails first, so this test cannot wedge the board.

static constexpr uint32_t kQspiBase   = 0x90000000u;
static constexpr uint32_t kLineSize   = 32u;
static constexpr uint32_t kRegion     = 15u;
static constexpr uint32_t kNotTried   = 0xFFFFFFFFu;

volatile Tpr4Result g_tpr4;


// ---- fault capture -----------------------------------------------------------
//
// Armed only around one load.  An unarmed MemManage is not ours: stop dead,
// as the default handler would.

static volatile uint32_t s_bArmed;
static volatile uint32_t s_bFaulted;
static volatile uint32_t s_nCfsr;
static volatile uint32_t s_nMmfar;

extern "C" void tpr4FaultRecover(uint32_t *pFrame)
{
    if ( 0u == s_bArmed ) {
        while ( true ) {}
    }

    const uint32_t cfsr = SCB->CFSR;
    s_nCfsr   = cfsr;
    s_nMmfar  = (cfsr & SCB_CFSR_MMARVALID_Msk) ? SCB->MMFAR : 0u;
    SCB->CFSR = cfsr; // write-one-to-clear

    // MemManage is always precise: the stacked PC is the faulting load, so
    // step over it.  A first halfword of 0xE800 or above means a 32-bit one.
    const uint16_t hw = *(const uint16_t *)pFrame[6];
    pFrame[6] += ((hw & 0xF800u) >= 0xE800u) ? 4u : 2u;

    s_bFaulted = 1u;
    s_bArmed   = 0u;
}

// Weak in libDaisy's startup.  'b', not 'bl', keeps EXC_RETURN in LR, so the
// ordinary return from tpr4FaultRecover is the exception return.
extern "C" __attribute__((naked)) void MemManage_Handler()
{
    __asm volatile("tst   lr, #4           \n"
                   "ite   eq               \n"
                   "mrseq r0, msp          \n"
                   "mrsne r0, psp          \n"
                   "b     tpr4FaultRecover \n");
}

// One byte read; true if it raised MemManage.
static bool readFaults(uint32_t nAddr)
{
    s_bFaulted = 0u;
    s_nCfsr    = 0u;
    s_nMmfar   = 0u;
    s_bArmed   = 1u;
    __DSB();
    __ISB();

    (void)*(volatile const uint8_t *)nAddr;

    __DSB();
    __ISB();
    s_bArmed = 0u;
    return 0u != s_bFaulted;
}


bool verify_pr4_guard_qspi_stall_line()
{
    const uint32_t nFsize = (QUADSPI->DCR & QUADSPI_DCR_FSIZE_Msk) >> QUADSPI_DCR_FSIZE_Pos;
    const uint32_t nLine  = kQspiBase + (1u << (nFsize + 1u)) - kLineSize;

    MPU->RNR = kRegion;
    __DSB();
    const uint32_t nRbar = MPU->RBAR;
    const uint32_t nRasr = MPU->RASR;
    const uint32_t nCtrl = MPU->CTRL;

    g_tpr4.nFsize   = nFsize;
    g_tpr4.nLine    = nLine;
    g_tpr4.nRbar    = nRbar;
    g_tpr4.nRasr    = nRasr;
    g_tpr4.nMpuCtrl = nCtrl;
    g_tpr4.nTrigger = kNotTried;
    g_tpr4.nCfsr    = kNotTried;
    g_tpr4.nMmfar   = kNotTried;
    g_tpr4.nBelow   = kNotTried;

    const bool bRegs = (nCtrl & MPU_CTRL_ENABLE_Msk)
                       && (nRbar & MPU_RBAR_ADDR_Msk) == nLine
                       && (nRasr & MPU_RASR_ENABLE_Msk)
                       && ((nRasr & MPU_RASR_SIZE_Msk) >> MPU_RASR_SIZE_Pos) == 4u // 2^(4+1) = 32
                       && 0u == (nRasr & MPU_RASR_SRD_Msk)
                       && 0u == ((nRasr & MPU_RASR_AP_Msk) >> MPU_RASR_AP_Pos)     // no access
                       && (nRasr & MPU_RASR_XN_Msk);
    if ( !bRegs ) {
        return false; // and leave the stall byte well alone
    }

    // Faults that are not enabled escalate to HardFault, which libDaisy owns.
    const uint32_t nShcsrWas = SCB->SHCSR;
    SCB->SHCSR |= SCB_SHCSR_MEMFAULTENA_Msk;
    __DSB();
    __ISB();

    const uint32_t nStallByte = nLine + kLineSize - 1u;
    g_tpr4.nTrigger = readFaults(nStallByte) ? 1u : 0u;
    g_tpr4.nCfsr    = s_nCfsr;
    g_tpr4.nMmfar   = s_nMmfar;

    g_tpr4.nBelow = readFaults(nLine - 4u) ? 1u : 0u;

    SCB->SHCSR = nShcsrWas;
    __DSB();
    __ISB();

    return 1u == g_tpr4.nTrigger
           && (g_tpr4.nCfsr & SCB_CFSR_DACCVIOL_Msk)
           && nStallByte == g_tpr4.nMmfar
           && 0u == g_tpr4.nBelow;
}
