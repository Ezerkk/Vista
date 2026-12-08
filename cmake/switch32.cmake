# ---------------------------------------------------------------------------
# cmake/switch32.cmake
#
# Graphics for the 32-bit (AArch32) Switch build, included from switch.cmake
# when SWITCH32 is set (deps32/cmake/Switch32.cmake's platform file sets it).
#
# OpenGL comes from mesa-switch32 (nvc0, static): the 32-bit SDK that mesa-nx's
# build-switch32.sh makes, or a prefix of its own. libEGL.a carries the nvc0
# driver, the compiler and nouveau's Horizon winsys; the rest are Mesa's utility
# libraries.
#
# A prefix built with NVK (mesa-switch32's "build32.sh nvk") also has
# lib/libvulkan.a: then Vulkan is linked too, prelinked into one object as the
# 64-bit build does (switch/localize_mesa_vulkan.sh), and VITA3K_SWITCH32_VULKAN
# is defined. Without it, the renderer reaches Vulkan only through
# vkGetInstanceProcAddr, which switch32_support.c answers with null, so
# creating an instance fails and OpenGL is used.
#
# Mesa's own lib/cmake/OpenGL package expects zstd and the 64-bit SDK's
# libraries, so OpenGL::GL is defined here instead.
# ---------------------------------------------------------------------------

set(SWITCH32_MESA "" CACHE PATH
	"mesa-switch32 install prefix (include/, lib/), e.g. the release zip's mesa-switch32/")
if(NOT SWITCH32_MESA AND DEFINED ENV{VITA3K_SWITCH32_MESA})
	set(SWITCH32_MESA "$ENV{VITA3K_SWITCH32_MESA}" CACHE PATH "mesa-switch32 install prefix" FORCE)
endif()
if(NOT SWITCH32_MESA AND EXISTS "${DEVKITPRO}/portlibs/switch32/lib/libEGL.a")
	set(SWITCH32_MESA "${DEVKITPRO}/portlibs/switch32" CACHE PATH "mesa-switch32 install prefix" FORCE)
endif()
if(NOT SWITCH32_MESA)
	message(FATAL_ERROR "SWITCH32_MESA is required: configure with -DSWITCH32_MESA=<mesa-switch32 prefix>.")
endif()

set(_switch32_mesa_libs
	GL EGL glapi mesa_util_c11 blake3 mesa_util mesa_util_simd xmlconfig expat z)
set(_switch32_mesa_archives)
foreach(_lib IN LISTS _switch32_mesa_libs)
	set(_archive "${SWITCH32_MESA}/lib/lib${_lib}.a")
	if(NOT EXISTS "${_archive}")
		message(FATAL_ERROR "Invalid mesa-switch32 prefix: missing ${_archive}")
	endif()
	list(APPEND _switch32_mesa_archives "${_archive}")
endforeach()
foreach(_header EGL/egl.h GL/gl.h GL/glext.h)
	if(NOT EXISTS "${SWITCH32_MESA}/include/${_header}")
		message(FATAL_ERROR "Invalid mesa-switch32 prefix: missing include/${_header}")
	endif()
endforeach()

# The archives reference each other in both directions (EGL <-> glapi <->
# mesa_util), so they are linked as one rescanned group, then libnx and the
# C++ runtime they also use.
if(NOT DEFINED CMAKE_LINK_GROUP_USING_RESCAN_SUPPORTED)
	set(CMAKE_LINK_GROUP_USING_RESCAN "LINKER:--start-group" "LINKER:--end-group")
	set(CMAKE_LINK_GROUP_USING_RESCAN_SUPPORTED TRUE)
endif()
string(JOIN "," _switch32_mesa_group ${_switch32_mesa_archives})

add_library(OpenGL::GL INTERFACE IMPORTED GLOBAL)
set_target_properties(OpenGL::GL PROPERTIES
	INTERFACE_INCLUDE_DIRECTORIES "${SWITCH32_MESA}/include"
	INTERFACE_LINK_LIBRARIES "$<LINK_GROUP:RESCAN,${_switch32_mesa_group}>;nx;stdc++;m")
add_library(OpenGL::EGL ALIAS OpenGL::GL)
set(OPENGL_FOUND TRUE)
set(OpenGL_FOUND TRUE)
set(OpenGL_EGL_FOUND TRUE)
set(OPENGL_INCLUDE_DIR "${SWITCH32_MESA}/include")
set(OPENGL_EGL_INCLUDE_DIRS "${SWITCH32_MESA}/include")

# zlib (psvpfstools needs it) is the one mesa-switch32 ships.
set(ZLIB_INCLUDE_DIR "${SWITCH32_MESA}/include" CACHE PATH "zlib headers (mesa-switch32)" FORCE)
set(ZLIB_LIBRARY "${SWITCH32_MESA}/lib/libz.a" CACHE FILEPATH "zlib (mesa-switch32)" FORCE)

# What external/CMakeLists.txt and vita3k/CMakeLists.txt read from the 64-bit
# section: no Vulkan SDK headers (Vita3K's own Vulkan-Headers are used), Mesa
# as the graphics link, and an empty target in place of the localized NVK.
set(SWITCH_VULKAN_INCLUDE_DIR "" CACHE INTERNAL "" FORCE)
if(EXISTS "${SWITCH32_MESA}/lib/libvulkan.a")
	set(SWITCH32_VULKAN ON)
	set(_local_dir "${CMAKE_BINARY_DIR}/mesa-vulkan-local")
	set(_local_object "${_local_dir}/libvulkan_local.o")
	set(_local_archive "${_local_dir}/libvulkan_local.a")
	add_custom_command(
		OUTPUT "${_local_object}" "${_local_archive}"
		COMMAND "${CMAKE_COMMAND}" -E make_directory "${_local_dir}"
		COMMAND bash "${CMAKE_SOURCE_DIR}/vita3k/switch/localize_mesa_vulkan.sh"
			"${SWITCH32_MESA}" "${_local_object}" "${_local_archive}"
			"$ENV{DEVKITPRO}/devkitARM/bin/arm-none-eabi-"
		DEPENDS
			"${SWITCH32_MESA}/lib/libvulkan.a"
			"${CMAKE_SOURCE_DIR}/vita3k/switch/localize_mesa_vulkan.sh"
		VERBATIM)
	add_custom_target(vita3k_mesa_vulkan_local DEPENDS "${_local_object}" "${_local_archive}")
	add_compile_definitions(VITA3K_SWITCH32_VULKAN)
	# The NVK object first, then the GL group: both come from one Mesa build,
	# so every utility object GL needs that NVK already brought is not pulled
	# again.
	set(SWITCH_VULKAN_LINK_LIBS "${_local_object}" OpenGL::GL CACHE INTERNAL "mesa-switch32 graphics link target" FORCE)
	set(SWITCH_VULKAN_LINK_DEPENDS ${_switch32_mesa_archives} "${SWITCH32_MESA}/lib/libvulkan.a" "${_local_object}"
		CACHE INTERNAL "mesa-switch32 relink inputs" FORCE)
else()
	set(SWITCH32_VULKAN OFF)
	set(SWITCH_VULKAN_LINK_LIBS OpenGL::GL CACHE INTERNAL "mesa-switch32 graphics link target" FORCE)
	set(SWITCH_VULKAN_LINK_DEPENDS ${_switch32_mesa_archives} CACHE INTERNAL "mesa-switch32 relink inputs" FORCE)
	add_custom_target(vita3k_mesa_vulkan_local)
endif()

file(STRINGS "${SWITCH32_MESA}/lib/pkgconfig/gl.pc" _switch32_gl_version REGEX "^Version: " LIMIT_COUNT 1)
message(STATUS "Switch32: OpenGL from mesa-switch32 (${_switch32_gl_version}) at ${SWITCH32_MESA}, Vulkan ${SWITCH32_VULKAN}")
