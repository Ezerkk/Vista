# The HOME menu shortcut's program: a 32-bit hbl32 loader (vita32fw) that starts
# Vista's native 32-bit NRO directly from sdmc:/switch/vista/forwarders/<tid>.cfg
# (or RomFS nextNroPath) with zero exefs.nsp overrides.
DEVKITPRO ?= /opt/devkitpro
LIBNX32   ?= $(DEVKITPRO)/libnx32
VERSION   ?= 1.0

CC      := $(DEVKITPRO)/devkitARM/bin/arm-none-eabi-gcc
TOOLS   := $(DEVKITPRO)/tools/bin
ELF2NSO ?= $(TOOLS)/elf2nso32
COMMON  := ../link
OUT     := out

ARCH    := -march=armv8-a+crc+crypto -mtune=cortex-a57 -mfloat-abi=softfp \
           -mfpu=neon-fp-armv8 -mtp=soft -marm -fPIE
CFLAGS  := -O2 -Wall -Wextra -ffunction-sections -fdata-sections $(ARCH) \
           -D__SWITCH__ -DVERSION='"$(VERSION)"' -I$(LIBNX32)/include
ASFLAGS := $(ARCH)
LDFLAGS := -specs=$(COMMON)/dcr32.specs -T $(COMMON)/dcr32.ld $(ARCH) \
           -Wl,--no-enum-size-warning -Wl,--wrap,exit
LIBS    := -L$(LIBNX32)/lib -lnx -lm

all: $(OUT)/hbl.nso $(OUT)/hbl.npdm $(OUT)/default.nacp

$(OUT)/crt0_reloc.o: $(COMMON)/crt0_reloc.c | $(OUT)
	$(CC) $(CFLAGS) -fno-builtin -fno-tree-loop-distribute-patterns -c $< -o $@

$(OUT)/main.o: main.c | $(OUT)
	$(CC) $(CFLAGS) -c $< -o $@

$(OUT)/trampoline.o: trampoline.s | $(OUT)
	$(CC) $(ASFLAGS) -c $< -o $@

$(OUT)/hbl.elf: $(OUT)/crt0_reloc.o $(OUT)/main.o $(OUT)/trampoline.o Makefile | $(OUT)
	$(CC) $(LDFLAGS) $(OUT)/crt0_reloc.o $(OUT)/main.o $(OUT)/trampoline.o $(LIBS) -o $@

$(OUT)/hbl.nso: $(OUT)/hbl.elf
	$(ELF2NSO) $< $@

$(OUT)/hbl.npdm: hbl.json | $(OUT)
	$(TOOLS)/npdmtool $< $@

$(OUT)/default.nacp: Makefile | $(OUT)
	$(TOOLS)/nacptool --create "Vista" "Vista" $(VERSION) $@

$(OUT):
	@mkdir -p $(OUT)

clean:
	@rm -rf $(OUT)

.PHONY: all clean
