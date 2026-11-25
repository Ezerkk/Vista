#!/usr/bin/env bash
set -euo pipefail

SDK_ROOT="$1"
OUTPUT_OBJECT="$2"
OUTPUT_ARCHIVE="$3"
DEVKITPRO="${DEVKITPRO:-/opt/devkitpro}"
# The 32-bit build passes devkitARM's prefix (cmake/switch32.cmake).
TOOLS="${4:-${DEVKITPRO}/devkitA64/bin/aarch64-none-elf-}"
LD="${TOOLS}ld"
NM="${TOOLS}nm"
AR="${TOOLS}ar"
INPUT_ARCHIVE="${SDK_ROOT}/lib/libvulkan.a"
TEMP_MERGED="${OUTPUT_OBJECT}.merged.tmp"
TEMP_ARCHIVE="${OUTPUT_ARCHIVE}.tmp"
TEMP_DIR="${OUTPUT_OBJECT}.dispatch.tmp"

cleanup() {
	rm -f "${TEMP_MERGED}" "${TEMP_ARCHIVE}"
	rm -rf "${TEMP_DIR}"
}
trap cleanup EXIT

# Mesa 26.3's merged libvulkan.a (nvk_archive_merge.py) carries all of libnvk,
# with its runtime, pre-linked as vulkan-dispatch.o, next to the runtime's own
# objects. Taking that object first, as a normal link of the archive does,
# leaves the archive only what it lacks; resolving a -u symbol from a runtime
# object first would bring both copies.
DISPATCH=()
if "${AR}" t "${INPUT_ARCHIVE}" | grep -qx 'vulkan-dispatch.o'; then
	mkdir -p "${TEMP_DIR}"
	(cd "${TEMP_DIR}" && "${AR}" x "${INPUT_ARCHIVE}" vulkan-dispatch.o)
	DISPATCH=("${TEMP_DIR}/vulkan-dispatch.o")
fi

"${LD}" -r \
	-u vk_icdGetInstanceProcAddr \
	-u vk_icdNegotiateLoaderICDInterfaceVersion \
	-u vk_icdGetPhysicalDeviceProcAddr \
	-u nvk_loaderless_GetInstanceProcAddr \
	-u nvk_loaderless_GetDeviceProcAddr \
	"${DISPATCH[@]}" \
	--start-group "${INPUT_ARCHIVE}" --end-group \
	-o "${TEMP_MERGED}"

for symbol in \
	vk_icdGetInstanceProcAddr \
	vk_icdNegotiateLoaderICDInterfaceVersion \
	vk_icdGetPhysicalDeviceProcAddr \
	nvk_loaderless_GetInstanceProcAddr \
	nvk_loaderless_GetDeviceProcAddr \
	nouveau_horizon_runtime_get \
	vkQueuePresentKHR \
	posix_memalign; do
	"${NM}" -g --defined-only "${TEMP_MERGED}" | \
		awk -v expected="${symbol}" '$NF == expected { found = 1 } END { exit !found }'
done

mv -f "${TEMP_MERGED}" "${OUTPUT_OBJECT}"
"${AR}" rcs "${TEMP_ARCHIVE}" "${OUTPUT_OBJECT}"
mv -f "${TEMP_ARCHIVE}" "${OUTPUT_ARCHIVE}"
