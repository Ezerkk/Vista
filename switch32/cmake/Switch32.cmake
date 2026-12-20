# CMake toolchain for Vista's native 32-bit (AArch32) Switch NRO build:
# devkitARM, libnx32, portlibs/switch32, and elf2nro32.
cmake_minimum_required(VERSION 3.13)

if(NOT CMAKE_SYSTEM_NAME)
	set(CMAKE_SYSTEM_NAME NintendoSwitch)
endif()

if(NOT DEFINED DEVKITPRO)
	if(DEFINED ENV{DEVKITPRO})
		set(DEVKITPRO "$ENV{DEVKITPRO}")
	else()
		set(DEVKITPRO "/opt/devkitpro")
	endif()
endif()
include("${DEVKITPRO}/cmake/dkp-initialize-path.cmake")
include(dkp-toolchain-common)
set(CMAKE_USER_MAKE_RULES_OVERRIDE "${DEVKITPRO}/cmake/dkp-rule-overrides.cmake")
set(DKP_BIN2S_ALIGNMENT 4)
__dkp_toolchain(devkitARM armv8-a arm-none-eabi)

get_filename_component(VISTA_SWITCH32_LINK_DIR "${CMAKE_CURRENT_LIST_DIR}/../link" ABSOLUTE)
list(INSERT CMAKE_MODULE_PATH 0 "${CMAKE_CURRENT_LIST_DIR}")

set(NX_ROOT ${DEVKITPRO}/libnx32)
set(DKP_INSTALL_PREFIX_INIT ${DEVKITPRO}/portlibs/switch32)

__dkp_platform_prefix(
	${DEVKITPRO}/portlibs/switch32
	${NX_ROOT}
)

find_program(PKG_CONFIG_EXECUTABLE NAMES arm-none-eabi-pkg-config HINTS "${DEVKITPRO}/portlibs/switch32/bin" NO_DEFAULT_PATH)

find_program(NX_ELF2NRO_EXE NAMES elf2nro32 elf2nro HINTS "${DEVKITPRO}/tools/bin")
find_program(NX_ELF2NSO_EXE NAMES elf2nso32 elf2nso HINTS "${DEVKITPRO}/tools/bin")
find_program(NX_BUILD_PFS0_EXE NAMES build_pfs0 HINTS "${DEVKITPRO}/tools/bin")
find_program(NX_NACPTOOL_EXE NAMES nacptool HINTS "${DEVKITPRO}/tools/bin")
find_program(NX_NPDMTOOL_EXE NAMES npdmtool HINTS "${DEVKITPRO}/tools/bin")
find_program(NX_UAM_EXE NAMES uam HINTS "${DEVKITPRO}/tools/bin")

find_file(NX_DEFAULT_ICON NAMES default_icon.jpg HINTS "${NX_ROOT}" NO_CMAKE_FIND_ROOT_PATH)
