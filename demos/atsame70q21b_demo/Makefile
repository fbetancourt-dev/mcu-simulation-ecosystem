CC = arm-none-eabi-gcc
OBJCOPY = arm-none-eabi-objcopy
SIZE = arm-none-eabi-size

CFLAGS = -mcpu=cortex-m7 -mthumb -mfloat-abi=hard -mfpu=fpv5-d16 -O2 -g -Wall -nostdlib -ffreestanding
LDFLAGS = -T same70q21b.ld -nostdlib -Wl,--gc-sections

BUILD_DIR = build
SRC_DIR = src

SRCS = $(SRC_DIR)/startup.c $(SRC_DIR)/main.c
OBJS = $(patsubst $(SRC_DIR)/%.c, $(BUILD_DIR)/%.o, $(SRCS))
TARGET = $(BUILD_DIR)/atsame70_demo.elf
BIN = $(BUILD_DIR)/atsame70_demo.bin
QSPI_TARGET = $(BUILD_DIR)/verify_qspi_same70.elf
DACC_TARGET = $(BUILD_DIR)/verify_dacc_same70.elf

all: $(TARGET) $(BIN) $(QSPI_TARGET) $(DACC_TARGET)

$(BUILD_DIR):
	mkdir -p $(BUILD_DIR)

$(BUILD_DIR)/%.o: $(SRC_DIR)/%.c | $(BUILD_DIR)
	$(CC) $(CFLAGS) -c $< -o $@

$(TARGET): $(OBJS)
	$(CC) $(CFLAGS) $(LDFLAGS) $^ -o $@
	$(SIZE) $@

$(QSPI_TARGET): verify_qspi_same70.c same70q21b.ld | $(BUILD_DIR)
	$(CC) $(CFLAGS) $(LDFLAGS) $< -o $@
	$(SIZE) $@

$(DACC_TARGET): verify_dacc_same70.c same70q21b.ld | $(BUILD_DIR)
	$(CC) $(CFLAGS) $(LDFLAGS) $< -o $@
	$(SIZE) $@

$(BIN): $(TARGET)
	$(OBJCOPY) -O binary $< $@

clean:
	rm -rf $(BUILD_DIR)

.PHONY: all clean
