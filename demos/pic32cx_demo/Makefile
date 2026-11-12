CC = arm-none-eabi-gcc
CFLAGS = -mcpu=cortex-m4 -mthumb -mfloat-abi=hard -mfpu=fpv4-sp-d16 -O2 -g -Wall -Wextra -ffreestanding -nostdlib -fno-delete-null-pointer-checks
LDFLAGS = -T pic32cx1025sg.ld

all: build/verify_full_pic32cx.elf

build/verify_full_pic32cx.elf: verify_full_pic32cx.c pic32cx1025sg.ld
	mkdir -p build
	$(CC) $(CFLAGS) $(LDFLAGS) $< -o $@

clean:
	rm -rf build

.PHONY: all clean
