CC = arm-none-eabi-gcc
OBJCOPY = arm-none-eabi-objcopy
SIZE = arm-none-eabi-size

BSP_DIR = Start/BoardSupport/Microchip/SAMV71Q21_SAMV71_XPlainedUltra
INC_DIRS = -IStart/Inc \
           -I$(BSP_DIR)/CoreSupport \
           -I$(BSP_DIR)/DeviceSupport \
           -I$(BSP_DIR)/Setup \
           -I$(BSP_DIR)/SEGGER

CFLAGS = -mcpu=cortex-m7 -mthumb -mfloat-abi=softfp -mfpu=fpv4-sp-d16 \
         -O2 -g -Wall -ffunction-sections -fdata-sections \
         -D__SAMV71Q21__ -DDEBUG=1 \
         $(INC_DIRS)

LDFLAGS = -mcpu=cortex-m7 -mthumb -mfloat-abi=softfp -mfpu=fpv4-sp-d16 \
          -T $(BSP_DIR)/Setup/samv71q21_flash.ld \
          -Wl,--gc-sections -Wl,-Map=build/atsame70_embos.map \
          --specs=nosys.specs

LIBS = -LStart/Lib -losT7VLDP_837070 -lm

SRCS = src/embos_test.c \
       $(BSP_DIR)/DeviceSupport/startup_sam.c \
       $(BSP_DIR)/DeviceSupport/system_sam.c \
       $(BSP_DIR)/Setup/RTOSInit_SAMV71.c \
       $(BSP_DIR)/Setup/OS_Error.c \
       $(BSP_DIR)/Setup/BSP.c \
       $(BSP_DIR)/Setup/OS_Syscalls.c \
       $(BSP_DIR)/Setup/OS_ThreadSafe.c \
       $(BSP_DIR)/Setup/JLINKMEM_Process.c \
       $(BSP_DIR)/SEGGER/SEGGER_RTT.c \
       $(BSP_DIR)/SEGGER/SEGGER_SYSVIEW.c \
       $(BSP_DIR)/SEGGER/SEGGER_SYSVIEW_Config_embOS.c \
       $(BSP_DIR)/SEGGER/SEGGER_SYSVIEW_embOS.c

ASMS = $(BSP_DIR)/SEGGER/SEGGER_RTT_ASM_ARMv7M.S

OBJS = $(patsubst %.c,build/%.o,$(SRCS)) $(patsubst %.S,build/%.o,$(ASMS))

all: build/atsame70_embos.elf build/atsame70_embos.bin

build/%.o: %.c
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) -c $< -o $@

build/%.o: %.S
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) -c $< -o $@

build/atsame70_embos.elf: $(OBJS)
	@mkdir -p $(dir $@)
	$(CC) $(LDFLAGS) $(OBJS) $(LIBS) -o $@
	$(SIZE) $@

build/atsame70_embos.bin: build/atsame70_embos.elf
	$(OBJCOPY) -O binary $< $@

clean:
	rm -rf build

.PHONY: all clean
