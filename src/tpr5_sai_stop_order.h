#ifndef __TPR5_SAI_STOP_ORDER_H
#define __TPR5_SAI_STOP_ORDER_H 1

#include "daisy_seed.h"

// What was seen per rate, for reading back with the debugger.
struct Tpr5Rate {
    uint32_t nHz;
    uint32_t nMckdiv;    // SAI1 block A (master) CR1.MCKDIV at that rate
    uint32_t nStuckB;    // stops that left block B (slave, RX) enabled
    uint32_t nStuckA;    // stops that left block A (master, TX) enabled
};

struct Tpr5Result {
    Tpr5Rate rate[2];    // 192 kHz (stock MCKDIV 1), 96 kHz (MCKDIV 0 or 1 with #733)
    uint32_t nTrials;    // StopAudio() calls per rate
    uint32_t nSwitched;  // 1 = 192 kHz -> 48 kHz completed, 0 = failed, ~0 = not tried
};

extern volatile Tpr5Result g_tpr5;

// true if StopAudio() always leaves both SAI1 blocks disabled, and a sample
// rate change away from 192 kHz then goes through
bool verify_pr5_sai_stop_order(daisy::DaisySeed &hw);

#endif
