# Makefile for Renesas RX66N (RXv3 core) Blinky Demo

TARGET      = rx66n_blinky
BUILD_DIR   = build
SRC_DIR     = src

CC          = rx-elf-gcc
OBJCOPY     = rx-elf-objcopy
OBJDUMP     = rx-elf-objdump
SIZE        = rx-elf-size

# CPU architecture flags for RX66N (RX600 series, RXv3 core with hardware FPU)
MCU_FLAGS   = -mcpu=rx600 -Wa,--mcpu=rxv3 -fpu

# Compiler and Linker flags
CFLAGS      = $(MCU_FLAGS) -O2 -Wall -Wextra -ffunction-sections -fdata-sections
LDFLAGS     = $(MCU_FLAGS) -T rx66n.ld -Wl,--gc-sections -Wl,-Map=$(BUILD_DIR)/$(TARGET).map

SRCS        = $(wildcard $(SRC_DIR)/*.c)
OBJS        = $(patsubst $(SRC_DIR)/%.c, $(BUILD_DIR)/%.o, $(SRCS))

.PHONY: all clean size

all: $(BUILD_DIR)/$(TARGET).elf $(BUILD_DIR)/$(TARGET).hex $(BUILD_DIR)/$(TARGET).bin $(BUILD_DIR)/$(TARGET).lst size

$(BUILD_DIR)/%.o: $(SRC_DIR)/%.c
	@mkdir -p $(BUILD_DIR)
	@echo "  CC    $<"
	$(CC) $(CFLAGS) -c $< -o $@

$(BUILD_DIR)/$(TARGET).elf: $(OBJS) rx66n.ld
	@echo "  LD    $@"
	$(CC) $(OBJS) $(LDFLAGS) -o $@

$(BUILD_DIR)/$(TARGET).hex: $(BUILD_DIR)/$(TARGET).elf
	@echo "  HEX   $@"
	$(OBJCOPY) -O ihex $< $@

$(BUILD_DIR)/$(TARGET).bin: $(BUILD_DIR)/$(TARGET).elf
	@echo "  BIN   $@"
	$(OBJCOPY) -O binary $< $@

$(BUILD_DIR)/$(TARGET).lst: $(BUILD_DIR)/$(TARGET).elf
	@echo "  LST   $@"
	$(OBJDUMP) -d -S $< > $@

size: $(BUILD_DIR)/$(TARGET).elf
	@echo "--------------------------------------------------"
	@echo "Memory Usage (RX66N Hardware):"
	$(SIZE) --format=berkeley $<
	@echo "--------------------------------------------------"

# QEMU Simulation targets (gdbsim-r5f562n8)
QEMU_TARGET = $(BUILD_DIR)/qemu_sim.bin
QEMU_ELF    = $(BUILD_DIR)/qemu_sim.elf

$(QEMU_ELF): $(OBJS) rx62n_qemu.ld
	@echo "  LD    $@ (QEMU Target)"
	$(CC) $(MCU_FLAGS) -T rx62n_qemu.ld -Wl,--gc-sections -o $@ $(OBJS)

$(QEMU_TARGET): $(QEMU_ELF)
	@echo "  BIN   $@ (512K Image)"
	$(OBJCOPY) -O binary $< $@

sim-build: $(QEMU_TARGET)
	@echo "Built QEMU simulation image: $(QEMU_TARGET)"

sim: $(QEMU_TARGET)
	@./simulate.sh

clean:
	rm -rf $(BUILD_DIR)

