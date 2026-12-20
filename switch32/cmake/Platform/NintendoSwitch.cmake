# Platform settings for Vista's native 32-bit (AArch32) Switch NRO build.
cmake_minimum_required(VERSION 3.13)
include_guard(GLOBAL)

include("${DEVKITPRO}/cmake/Platform/NintendoSwitch.cmake")
set(SWITCH32 TRUE)

# softfp is the ABI of libnx32 and of devkitARM's newlib. Enums are ints, as in
# the libraries of this SDK: devkitARM's short ones break what Mesa, FFmpeg and
# SDL expect, and what the system reads.
set(NX_ARCH_SETTINGS "-march=armv8-a+crc+crypto -mtune=cortex-a57 -mfloat-abi=softfp -mfpu=neon-fp-armv8 -mtp=soft -ftls-model=local-exec")
set(NX_COMMON_FLAGS  "-include ${NX_ROOT}/switch32_types.h -ffunction-sections -fdata-sections -D__SWITCH__ -fno-short-enums")
set(NX_LINKER_FLAGS  "-L${NX_ROOT}/lib -L${DEVKITPRO}/portlibs/switch32/lib -fPIE -specs=${VISTA_SWITCH32_LINK_DIR}/vista32.specs -T ${VISTA_SWITCH32_LINK_DIR}/dcr32.ld")

__dkp_init_platform_settings(NX)
