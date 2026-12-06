#ifndef __TPR3_OPTIMISE_SDRAM_ROW_TIMING_H
#define __TPR3_OPTIMISE_SDRAM_ROW_TIMING_H 1

#include "daisy_seed.h"

// do a throughput measurement to see what we are getting
struct SdramThroughput { float read_MBps; float write_MBps; };
SdramThroughput verify_pr3_optimise_sdram_row_timing();

#endif
