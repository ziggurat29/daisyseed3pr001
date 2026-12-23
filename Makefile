# daisyseed3pr001: testing configuration of libDaisy on the Daisy Seed 3.
#
# Build in Docker from Git Bash:   ./build.sh
# or inside the toolchain image:   make
#
# Toolchain flags, -D defines, include paths, startup code and the linker
# script all come from libDaisy's core/Makefile, which this file includes.
# Deliberately NOT duplicated here: libDaisy's set is the authoritative one,
# and a hand-rolled copy silently drifts (e.g. HSE_VALUE, which the Seed 3
# needs at 16000000, not the HAL's 25 MHz default).

TARGET = daisyseed3pr001

LIBDAISY_DIR     = libs/libDaisy
SYSTEM_FILES_DIR = $(LIBDAISY_DIR)/core

CPP_SOURCES = src/main.cpp src/tpr0_voltage_scaling_in_boost.cpp src/tpr1_avoid_qspi_bus_stall.cpp src/tpr2_correct_sdram_refresh_rate.cpp src/tpr3_optimise_sdram_row_timing.cpp src/tpr4_guard_qspi_stall_line.cpp src/tpr5_sai_stop_order.cpp src/tpr6_sai_min_clocks_off.cpp

C_INCLUDES += -Isrc

# Per-build defines, so a proof and its remedy are the same source built twice
# rather than an edit in between. Run ./build.sh clean first, since changing
# this does not by itself invalidate the objects. For example:
#   ./build.sh clean && ./build.sh EXTRA_DEFS=-DFIX_SYSCFG_CLK=1
EXTRA_DEFS ?=
C_DEFS += $(EXTRA_DEFS)

# APP_TYPE selects the linker script and the flash destination:
#   BOOT_NONE   internal flash @ 0x08000000, core/STM32H750IB_flash.lds (default)
#   BOOT_SRAM   Daisy bootloader -> SRAM,    core/STM32H750IB_sram.lds
#   BOOT_QSPI   Daisy bootloader -> QSPI,    core/STM32H750IB_qspi.lds
APP_TYPE ?= BOOT_NONE

include $(SYSTEM_FILES_DIR)/Makefile

# libDaisy's static library (libs/libDaisy/build/libdaisy.a) is a link-time
# prerequisite but is not built by the rules above. Build it once, and again
# after the submodule moves. build.sh does this automatically on first use.
.PHONY: libdaisy
libdaisy:
	$(MAKE) -C $(LIBDAISY_DIR)

# ...but it IS tracked: re-link whenever it is newer than the elf, so that
# `./build.sh libdaisy && ./build.sh` is enough without a clean in between.
$(BUILD_DIR)/$(TARGET).elf: $(LIBDAISY_DIR)/build/libdaisy.a

.PHONY: dump
dump: $(BUILD_DIR)/$(TARGET).elf
	$(PREFIX)readelf -h -S $<
	$(SZ) -A $<

# Lint libDaisy's src/ exactly as its upstream CI does (style.yml: clang-format
# 10, every .h/.cpp under src/, whole files). Silent = a PR will pass. Upstream
# itself is clean under this, so any error is ours. Check only; never rewrites.
.PHONY: format-check
format-check:
	cd $(LIBDAISY_DIR) && find src \( -name '*.cpp' -o -name '*.h' \) -print0 \
	    | xargs -0 clang-format --dry-run --Werror
