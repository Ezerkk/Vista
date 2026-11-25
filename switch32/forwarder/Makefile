# The HOME menu shortcut's program: a 64-bit hbloader that starts the NRO its
# config names (sdmc:/switch/vita3k32/forwarders/<program id>.cfg). From
# NaGaa95's Vita3K-nx switch-launcher/fwd. Built with devkitA64 (build.sh runs
# it in Docker); out/ holds hbl.nso, hbl.npdm and default.nacp.
DEVKITPRO ?= /opt/devkitpro
VERSION ?= 1.0

CC     := $(DEVKITPRO)/devkitA64/bin/aarch64-none-elf-gcc
TOOLS  := $(DEVKITPRO)/tools/bin
OUT    := out

CFLAGS := -specs=$(DEVKITPRO)/libnx/switch.specs \
          -march=armv8-a+crc+crypto -mtune=cortex-a57 -mtp=soft \
          -fPIE -O2 -flto=auto -DNDEBUG -Wall -Wextra -ffunction-sections -fdata-sections \
          -fno-ident -ffile-prefix-map=$(CURDIR)=. -fmacro-prefix-map=$(CURDIR)=. \
          -I$(DEVKITPRO)/libnx/include \
          -D__SWITCH__ -DVERSION='"$(VERSION)"'
LDFLAGS := -L$(DEVKITPRO)/libnx/lib -lnx -flto=auto -Wl,--gc-sections -Wl,--build-id=none -Wl,--wrap,exit

all: $(OUT)/hbl.nso $(OUT)/hbl.npdm $(OUT)/default.nacp

$(OUT)/hbl.elf: main.c trampoline.s Makefile | $(OUT)
	$(CC) main.c trampoline.s -o $@ $(CFLAGS) $(LDFLAGS)

$(OUT)/hbl.nso: $(OUT)/hbl.elf
	$(TOOLS)/elf2nso $< $@

$(OUT)/hbl.npdm: hbl.json | $(OUT)
	$(TOOLS)/npdmtool $< $@

$(OUT)/default.nacp: Makefile | $(OUT)
	$(TOOLS)/nacptool --create "Vita3K 32-bit" "Vita3K 32-bit" $(VERSION) $@

$(OUT):
	@mkdir -p $(OUT)

clean:
	@rm -rf $(OUT)

.PHONY: all clean
