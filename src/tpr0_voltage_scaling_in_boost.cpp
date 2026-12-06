
#include "tpr0_voltage_scaling_in_boost.h"

// VOS0 on the H750 is VOS1 (D3CR.VOS = 0b11) plus SYSCFG overdrive (PWRCR.ODEN).
// ODEN only sticks if SYSCFG was clocked when it was written, which is the bug.
bool verify_pr0_voltage_scaling_in_boost() {
    const bool bVos1 = ((PWR->D3CR & PWR_D3CR_VOS_Msk) >> PWR_D3CR_VOS_Pos) == 3u;
    const bool bOden = (SYSCFG->PWRCR & SYSCFG_PWRCR_ODEN) != 0u;
    return bVos1 && bOden;
}
