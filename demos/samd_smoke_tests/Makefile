CC = arm-none-eabi-gcc
CFLAGS_COMMON = -O2 -nostartfiles -Wall -Wextra

CFLAGS_D51 = -mcpu=cortex-m4 -mthumb $(CFLAGS_COMMON) -T samd51.ld
CFLAGS_D20 = -mcpu=cortex-m0plus -mthumb $(CFLAGS_COMMON) -T samd20.ld

TARGETS = verify_silicon_asm_samd20.elf verify_qspi_samd51.elf verify_sys_samd51.elf verify_dac_samd51.elf verify_dac_samd20.elf verify_adc_samd20.elf verify_full_samd51.elf verify_full_samd20.elf verify_sercom_samd20.elf verify_gclk_samd20.elf verify_gclk_negative_cases.elf verify_eic_samd20.elf verify_eic_negative_cases.elf verify_wdt_samd20.elf verify_rtc_samd20.elf verify_pm_samd20.elf verify_pm_negative_cases.elf verify_sysctrl_samd20.elf verify_sysctrl_negative_cases.elf verify_port_samd20.elf verify_port_negative_cases.elf verify_dsu_samd20.elf verify_dsu_negative_cases.elf verify_nvmctrl_samd20.elf verify_nvmctrl_negative_cases.elf

all: $(TARGETS)

verify_silicon_asm_samd20.elf: verify_silicon_asm_samd20.s samd20.ld
	$(CC) $(CFLAGS_D20) $< -o $@

verify_qspi_samd51.elf: verify_qspi_samd51.c samd51.ld
	$(CC) $(CFLAGS_D51) $< -o $@

verify_sys_samd51.elf: verify_sys_samd51.c samd51.ld
	$(CC) $(CFLAGS_D51) $< -o $@

verify_dac_samd51.elf: verify_dac_samd51.c samd51.ld
	$(CC) $(CFLAGS_D51) $< -o $@

verify_dac_samd20.elf: verify_dac_samd20.c samd20.ld
	$(CC) $(CFLAGS_D20) $< -o $@

verify_adc_samd20.elf: verify_adc_samd20.c samd20.ld
	$(CC) $(CFLAGS_D20) $< -o $@

verify_sercom_samd20.elf: verify_sercom_samd20.c samd20.ld
	$(CC) $(CFLAGS_D20) $< -o $@

verify_full_samd51.elf: verify_full_samd51.c samd51.ld
	$(CC) $(CFLAGS_D51) $< -o $@

verify_full_samd20.elf: verify_full_samd20.c samd20.ld
	$(CC) $(CFLAGS_D20) $< -o $@

verify_gclk_samd20.elf: verify_gclk_samd20.c samd20.ld
	$(CC) $(CFLAGS_D20) $< -o $@

verify_gclk_negative_cases.elf: verify_gclk_negative_cases.c samd20.ld
	$(CC) $(CFLAGS_D20) $< -o $@

verify_eic_samd20.elf: verify_eic_samd20.c samd20.ld
	$(CC) $(CFLAGS_D20) $< -o $@

verify_eic_negative_cases.elf: verify_eic_negative_cases.c samd20.ld
	$(CC) $(CFLAGS_D20) $< -o $@

verify_wdt_samd20.elf: verify_wdt_samd20.c samd20.ld
	$(CC) $(CFLAGS_D20) $< -o $@

verify_rtc_samd20.elf: verify_rtc_samd20.c samd20.ld
	$(CC) $(CFLAGS_D20) $< -o $@

verify_pm_samd20.elf: verify_pm_samd20.c samd20.ld
	$(CC) $(CFLAGS_D20) $< -o $@

verify_pm_negative_cases.elf: verify_pm_negative_cases.c samd20.ld
	$(CC) $(CFLAGS_D20) $< -o $@

verify_sysctrl_samd20.elf: verify_sysctrl_samd20.c samd20.ld
	$(CC) $(CFLAGS_D20) $< -o $@

verify_sysctrl_negative_cases.elf: verify_sysctrl_negative_cases.c samd20.ld
	$(CC) $(CFLAGS_D20) $< -o $@

verify_port_samd20.elf: verify_port_samd20.c samd20.ld
	$(CC) $(CFLAGS_D20) $< -o $@

verify_port_negative_cases.elf: verify_port_negative_cases.c samd20.ld
	$(CC) $(CFLAGS_D20) $< -o $@

verify_dsu_samd20.elf: verify_dsu_samd20.c samd20.ld
	$(CC) $(CFLAGS_D20) $< -o $@

verify_dsu_negative_cases.elf: verify_dsu_negative_cases.c samd20.ld
	$(CC) $(CFLAGS_D20) $< -o $@

verify_nvmctrl_samd20.elf: verify_nvmctrl_samd20.c samd20.ld
	$(CC) $(CFLAGS_D20) $< -o $@

verify_nvmctrl_negative_cases.elf: verify_nvmctrl_negative_cases.c samd20.ld
	$(CC) $(CFLAGS_D20) $< -o $@

clean:
	rm -f $(TARGETS)

.PHONY: all clean
