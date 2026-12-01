# Makefile for STMicroelectronics STR710RZ (ARM7TDMI / ARMv4T) Firmware Demos
# Copyright (c) 2026 Francisco Betancourt

CC      = arm-none-eabi-gcc
OBJCOPY = arm-none-eabi-objcopy
OBJDUMP = arm-none-eabi-objdump
SIZE    = arm-none-eabi-size

CFLAGS  = -mcpu=arm7tdmi -marm -O2 -Wall -Wextra -ffreestanding -nostdlib -Isrc
LDFLAGS = -T str710.ld -nostdlib -Wl,--gc-sections

BUILD_DIR = build

# Targets
DEMO_ELF = $(BUILD_DIR)/str710_demo.elf
DEMO_BIN = $(BUILD_DIR)/str710_demo.bin

GTD_ELF  = $(BUILD_DIR)/str710_gtd_demo.elf
GTD_BIN  = $(BUILD_DIR)/str710_gtd_demo.bin

DEMO_OBJS = $(BUILD_DIR)/startup.o $(BUILD_DIR)/main.o
GTD_OBJS  = $(BUILD_DIR)/startup.o $(BUILD_DIR)/gpio_str710.o $(BUILD_DIR)/uc1608.o $(BUILD_DIR)/keyscan.o $(BUILD_DIR)/main_gtd.o

all: $(DEMO_BIN) $(GTD_BIN)

$(BUILD_DIR):
	mkdir -p $(BUILD_DIR)

# Common Assembly Startup
$(BUILD_DIR)/startup.o: src/startup.s | $(BUILD_DIR)
	$(CC) $(CFLAGS) -c $< -o $@

# Original Hardware Test Demo Objects
$(BUILD_DIR)/main.o: src/main.c | $(BUILD_DIR)
	$(CC) $(CFLAGS) -c $< -o $@

$(DEMO_ELF): $(DEMO_OBJS) str710.ld
	$(CC) $(CFLAGS) $(DEMO_OBJS) $(LDFLAGS) -Wl,-Map=$(BUILD_DIR)/str710_demo.map -o $@
	$(SIZE) $@

$(DEMO_BIN): $(DEMO_ELF)
	$(OBJCOPY) -O binary $< $@

# GTD Display (UC1608 240x128) & Keypad Demo Objects
$(BUILD_DIR)/gpio_str710.o: src/gpio_str710.c src/gpio_str710.h | $(BUILD_DIR)
	$(CC) $(CFLAGS) -c $< -o $@

$(BUILD_DIR)/uc1608.o: src/uc1608.c src/uc1608.h src/gpio_str710.h | $(BUILD_DIR)
	$(CC) $(CFLAGS) -c $< -o $@

$(BUILD_DIR)/keyscan.o: src/keyscan.c src/keyscan.h src/gpio_str710.h | $(BUILD_DIR)
	$(CC) $(CFLAGS) -c $< -o $@

$(BUILD_DIR)/main_gtd.o: src/main_gtd.c src/gpio_str710.h src/uc1608.h src/keyscan.h | $(BUILD_DIR)
	$(CC) $(CFLAGS) -c $< -o $@

$(GTD_ELF): $(GTD_OBJS) str710.ld
	$(CC) $(CFLAGS) $(GTD_OBJS) $(LDFLAGS) -Wl,-Map=$(BUILD_DIR)/str710_gtd_demo.map -o $@
	$(SIZE) $@

$(GTD_BIN): $(GTD_ELF)
	$(OBJCOPY) -O binary $< $@

clean:
	rm -rf $(BUILD_DIR)

.PHONY: all clean
