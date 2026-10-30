CC = arm-none-eabi-gcc
OBJCOPY = arm-none-eabi-objcopy
SIZE = arm-none-eabi-size

CFLAGS = -fno-builtin -mcpu=cortex-m7 -mthumb -mfpu=fpv5-d16 -mfloat-abi=hard -O2 -Wall -Wextra -ffunction-sections -fdata-sections -nostdlib
LDFLAGS = -T same70q21b.ld -Wl,--gc-sections -Wl,-Map=build/atsame70_demo.map

all: build/atsame70_demo.elf build/atsame70_demo.hex build/atsame70_demo.bin

build/atsame70_demo.elf: src/main.c same70q21b.ld
	mkdir -p build
	$(CC) $(CFLAGS) $(LDFLAGS) src/main.c -o $@
	$(SIZE) $@

build/atsame70_demo.hex: build/atsame70_demo.elf
	$(OBJCOPY) -O ihex $< $@

build/atsame70_demo.bin: build/atsame70_demo.elf
	$(OBJCOPY) -O binary $< $@

clean:
	rm -rf build

.PHONY: all clean
