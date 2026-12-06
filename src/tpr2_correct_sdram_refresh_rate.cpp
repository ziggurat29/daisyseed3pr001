
#include "tpr2_correct_sdram_refresh_rate.h"

// 64 ms / 8192 rows * 100 MHz SDCLK - 20 = 761.  libDaisy ships 2054 (~168 ms).
static constexpr uint32_t kRefreshCount = 761u;

bool verify_pr2_correct_sdram_refresh_rate() {
    const uint32_t nCount = (FMC_Bank5_6_R->SDRTR & FMC_SDRTR_COUNT_Msk) >> FMC_SDRTR_COUNT_Pos;
    return nCount == kRefreshCount;
}
