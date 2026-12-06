
#include "tpr3_optimise_sdram_row_timing.h"


SdramThroughput verify_pr3_optimise_sdram_row_timing() {
    // XXX could do a throughput measurement to see what we are getting.  if
    // improved timing is applied, we should see XXX MB/s instead of YYY as
    // per our prior measurements.
    return SdramThroughput { 13.0f, 13.0f };    //XXX placeholder; approximately what current libDaisy gets 13 MB/s
}

