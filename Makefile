TOOLCHAIN ?= $(HOME)/tools/arm-gnu-toolchain-14.2.rel1-x86_64-arm-none-eabi/bin/arm-none-eabi-
CC      = $(TOOLCHAIN)gcc
OBJCOPY = $(TOOLCHAIN)objcopy
SIZE    = $(TOOLCHAIN)size

# version: major 0-3, minor 0-3, patch 0-15 (Tuya one-byte encoding xx.yy.zzzz)
VMAJ ?= 2
VMIN ?= 2
VPAT ?= 0
VERSION = $(VMAJ).$(VMIN).$(VPAT)
VERBYTE = $(shell echo $$(( ($(VMAJ) << 6) | ($(VMIN) << 4) | $(VPAT) )))

CFLAGS  = -mcpu=cortex-m0plus -mthumb -Os -g -Wall -Wextra -ffunction-sections -fdata-sections \
          -fno-common -DFW_VERSION=\"$(VERSION)\" -DFW_VER_BYTE=$(VERBYTE) -Isrc
LDFLAGS = -mcpu=cortex-m0plus -mthumb -Wl,--gc-sections -nostartfiles --specs=nano.specs

APP_SRC = $(filter-out src/flash.c,$(wildcard src/*.c)) src/flash.c
APP_OBJ = $(APP_SRC:src/%.c=build/app/%.o)
BOOT_OBJ = build/boot/boot.o build/boot/flash.o

all: build/app.bin build/boot.bin build/full.bin build/trv06-$(VERSION).ota.bin

build/app/%.o: src/%.c src/*.h | build/app
	$(CC) $(CFLAGS) -c $< -o $@
build/boot/boot.o: boot/boot.c src/*.h | build/boot
	$(CC) $(CFLAGS) -c $< -o $@
build/boot/flash.o: src/flash.c src/*.h | build/boot
	$(CC) $(CFLAGS) -c $< -o $@

build/app.elf: $(APP_OBJ) ld/hc32l130.ld
	$(CC) $(LDFLAGS) -T ld/hc32l130.ld -Wl,-Map=build/app.map $(APP_OBJ) -lm -o $@
	$(SIZE) $@
build/boot.elf: $(BOOT_OBJ) ld/boot.ld
	$(CC) $(LDFLAGS) -T ld/boot.ld $(BOOT_OBJ) -o $@
	$(SIZE) $@

build/%.bin: build/%.elf
	$(OBJCOPY) -O binary $< $@
	@python3 -c "import sys;p=sys.argv[1];d=open(p,'rb').read();open(p,'wb').write(d+b'\xff'*((-len(d))%4))" $@

# image for SWD: bootloader @0x0000 + app @0x1000
build/full.bin: build/boot.bin build/app.bin
	python3 -c "import sys;b=open('build/boot.bin','rb').read();a=open('build/app.bin','rb').read();open('build/full.bin','wb').write(b+b'\xff'*(0x1000-len(b))+a)"

# image for Zigbee update (= app slot content)
build/trv06-$(VERSION).ota.bin: build/app.bin
	cp $< $@

build/app build/boot:
	mkdir -p $@

clean:
	rm -rf build
.PHONY: all clean
