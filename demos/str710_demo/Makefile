# Makefile for STMicroelectronics STR710RZ (ARM7TDMI / ARMv4T) Demo
# Copyright (c) 2026 Francisco Betancourt

CC      = arm-none-eabi-gcc
AS      = arm-none-eabi-as
OBJCOPY = arm-none-eabi-objcopy
OBJDUMP = arm-none-eabi-objdump
SIZE    = arm-none-eabi-size

CFLAGS  = -mcpu=arm7tdmi -marm -O2 -Wall -Wextra -ffreestanding -nostdlib -Isrc
LDFLAGS = -T str710.ld -nostdlib -Wl,--gc-sections -Wl,-Map=build/str710_demo.map

BUILD_DIR = build
TARGET_ELF = $(BUILD_DIR)/str710_demo.elf
TARGET_BIN = $(BUILD_DIR)/str710_demo.bin

SRCS_C = src/main.c
SRCS_S = src/startup.s

OBJS = $(BUILD_DIR)/startup.o $(BUILD_DIR)/main.o

all: $(TARGET_BIN)

$(BUILD_DIR):
	mkdir -p $(BUILD_DIR)

$(BUILD_DIR)/startup.o: src/startup.s | $(BUILD_DIR)
	$(CC) $(CFLAGS) -c $< -o $@

$(BUILD_DIR)/main.o: src/main.c | $(BUILD_DIR)
	$(CC) $(CFLAGS) -c $< -o $@

$(TARGET_ELF): $(OBJS) str710.ld
	$(CC) $(CFLAGS) $(OBJS) $(LDFLAGS) -o $@
	$(SIZE) $@

$(TARGET_BIN): $(TARGET_ELF)
	$(OBJCOPY) -O binary $< $@

clean:
	rm -rf $(BUILD_DIR)

.PHONY: all clean
