# Lemote Yeeloong 8089B Unified ARC Bootloader (NT8089B.ELF) Makefile
CROSS_COMPILE ?= mipsel-linux-gnu-

PMON_FLAGS    = -EL -march=mips3 -mabi=32 -msoft-float -G0 -mno-abicalls -fno-pic -fno-pie -Wa,-mfix-loongson2f-jump,-mfix-loongson2f-nop
M0_PMON_FLAGS = -EL -march=mips3 -mabi=32 -msoft-float -G0 -mno-abicalls -fno-pic -fno-pie -Wa,-mfix-loongson2f-nop
CFLAGS        = -std=c11 -O2 -g -Wall -Wextra -Werror -ffreestanding -fno-stack-protector -fno-unwind-tables -fno-asynchronous-unwind-tables
CLEAN_FLAGS   = -DARC_PMON_SETUP -DARC_PMON_UI_PREVIEW -DPMON_NATIVE_EXECUTE -DPMON_CACHE_PUBLISH -DPMON_STACK_PUBLISH

OBJS = \
	build/pmon-native-start.o \
	build/pmon-handoff.o \
	build/pmon-arc.o \
	build/pmon-sm712-config.o \
	build/fat.o \
	build/ecoff.o \
	build/pmon-loaded-image.o \
	build/pmon-m0-ecoff.o \
	build/pmon-setup-ide.o \
	build/pmon-keyboard.o \
	build/pmon-m0-2f.o \
	build/pmon-setup-user-entry.o \
	build/pmon-sm712.o \
	build/pmon-pci.o \
	build/pmon-pci-call.o \
	build/pmon-native-console-file.o \
	build/pmon-m0-boot.o \
	build/pmon-m0-diag.o \
	build/pmon-m2-hal.o \
	build/pmon-m0-entry.o \
	build/pmon-clean-provider.o \
	build/pmon-m0-console.o \
	build/pmon-clean-vectors.o

.PHONY: all clean
all: build/nt8089b.elf build/nt8089b-debug.elf

build:
	mkdir -p build

build/nt8089b-debug.elf: $(OBJS) pmon-clean.ld
	$(CROSS_COMPILE)ld -m elf32ltsmip --gc-sections -T pmon-clean.ld -o $@ $(OBJS)

build/nt8089b.elf: build/nt8089b-debug.elf
	$(CROSS_COMPILE)strip -g -o $@ $<

build/pmon-native-start.o: pmon-native-start.S | build
	$(CROSS_COMPILE)gcc $(PMON_FLAGS) -g -c $< -o $@

build/pmon-handoff.o: ../probe/handoff/pmon_handoff.c | build
	$(CROSS_COMPILE)gcc $(PMON_FLAGS) $(CFLAGS) -ffunction-sections -c $< -o $@

build/pmon-arc.o: arc.c arc.h | build
	$(CROSS_COMPILE)gcc $(PMON_FLAGS) $(CFLAGS) -ffunction-sections -c $< -o $@

build/pmon-sm712-config.o: pmon-sm712-config.c config.c config.h | build
	$(CROSS_COMPILE)gcc $(PMON_FLAGS) $(CFLAGS) -Os -DARC_PMON_8089B_I8042 -c $< -o $@

build/fat.o: fat.c fat.h | build
	$(CROSS_COMPILE)gcc -EL -march=mips3 -mabi=32 -msoft-float -G0 -mno-abicalls -fno-pic -fno-pie $(CFLAGS) -c $< -o $@

build/ecoff.o: ecoff.c ecoff.h | build
	$(CROSS_COMPILE)gcc -EL -march=mips3 -mabi=32 -msoft-float -G0 -mno-abicalls -fno-pic -fno-pie $(CFLAGS) -c $< -o $@

build/pmon-loaded-image.o: loaded-image.c loaded-image.h | build
	$(CROSS_COMPILE)gcc $(PMON_FLAGS) $(CFLAGS) -ffunction-sections -c $< -o $@

build/pmon-m0-ecoff.o: pmon-m0-ecoff.c ecoff.h fat.h loaded-image.h loaded-image-generated.h pmon-native.h fat-source-generated.h | build
	$(CROSS_COMPILE)gcc $(M0_PMON_FLAGS) $(CFLAGS) -Os -ffunction-sections -fdata-sections -DARC_PMON_NATIVE -c $< -o $@

build/pmon-setup-ide.o: qemu-ide.c qemu-ide.h | build
	$(CROSS_COMPILE)gcc $(PMON_FLAGS) $(CFLAGS) -Os -DARC_PMON_SETUP -DARC_PMON_NATIVE -DATA_PCI_IO_KSEG1=0xbfd00000u -c $< -o $@

build/pmon-keyboard.o: pmon-keyboard.c pmon-keyboard.h | build
	$(CROSS_COMPILE)gcc $(PMON_FLAGS) $(CFLAGS) -c $< -o $@

build/pmon-m0-2f.o: pmon-coherency-2f.c qemu-nt-2f.c | build
	$(CROSS_COMPILE)gcc $(M0_PMON_FLAGS) $(CFLAGS) -Os -ffunction-sections -fdata-sections -DARC_PMON_SETUP -c $< -o $@

build/pmon-setup-user-entry.o: qemu-nt-2f-entry.S | build
	$(CROSS_COMPILE)gcc $(PMON_FLAGS) -DARC_NT_SETUP_2F -g -c $< -o $@

build/pmon-sm712.o: ../probe/handoff/sm712_board.c | build
	$(CROSS_COMPILE)gcc $(PMON_FLAGS) $(CFLAGS) -c $< -o $@

build/pmon-pci.o: ../probe/handoff/pmon_pci.c | build
	$(CROSS_COMPILE)gcc $(PMON_FLAGS) $(CFLAGS) -c $< -o $@

build/pmon-pci-call.o: ../probe/handoff/pci-call.S | build
	$(CROSS_COMPILE)gcc $(PMON_FLAGS) -g -c $< -o $@

build/pmon-native-console-file.o: file.c file.h | build
	$(CROSS_COMPILE)gcc $(PMON_FLAGS) $(CFLAGS) -ffunction-sections -fdata-sections -c $< -o $@

build/pmon-m0-boot.o: pmon-m0-boot.c pmon-boot-r14-framebuf.h | build
	$(CROSS_COMPILE)gcc $(M0_PMON_FLAGS) $(CFLAGS) -Os -ffunction-sections -fdata-sections $(CLEAN_FLAGS) -c $< -o $@

build/pmon-m0-diag.o: pmon-m0-diag.c pmon-m0-diag.h | build
	$(CROSS_COMPILE)gcc $(M0_PMON_FLAGS) $(CFLAGS) -Os -ffunction-sections -fdata-sections -fno-jump-tables -c $< -o $@

build/pmon-m2-hal.o: pmon-m2-hal.c pmon-m0-diag.h | build
	$(CROSS_COMPILE)gcc $(M0_PMON_FLAGS) $(CFLAGS) -Os -ffunction-sections -fdata-sections -fno-jump-tables -c $< -o $@

build/pmon-m0-entry.o: pmon-m0-entry.S pmon-uncached-r9-entry.S | build
	$(CROSS_COMPILE)gcc $(M0_PMON_FLAGS) -g -c $< -o $@

build/pmon-clean-provider.o: pmon-clean-provider.c qemu.c fat-source-generated.h | build
	$(CROSS_COMPILE)gcc $(PMON_FLAGS) $(CFLAGS) -Os -DARC_PMON_SETUP -DARC_PMON_NATIVE -DARC_QEMU_FAT -DARC_QEMU_ECOFF -DARC_QEMU_NT -c $< -o $@

build/pmon-m0-console.o: pmon-sm712-console.c pmon-text-console.c | build
	$(CROSS_COMPILE)gcc $(M0_PMON_FLAGS) $(CFLAGS) -Os -ffunction-sections -fdata-sections -c $< -o $@

build/pmon-clean-vectors.o: qemu-nt-vectors.S | build
	$(CROSS_COMPILE)gcc $(PMON_FLAGS) -g -c $< -o $@

clean:
	rm -rf build
