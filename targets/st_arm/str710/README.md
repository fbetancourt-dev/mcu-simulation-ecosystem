# STMicroelectronics STR710 Target (`ARM7TDMI` / `ARMv4T`)

Platform description, startup script, and hardware configuration reference for the **STR710FZ2 / STR710RZ** in **Renode v1.17.0+** (with parity support in **QEMU 11.1.3** `str710-eval`).

## Files

- `str710.repl`: Full SoC platform description (256 KB Flash @ `0x40000000` + `0x00000000` boot alias, 16 KB Data Flash @ `0x400C0000`, 64 KB SRAM @ `0x20000000`, 64 MB EMI @ `0x60000000`, PRCCU, EIC, XTI, APB1/APB2 bridges, 4x UART, 2x I2C, 2x BSPI, CAN, USB Device, 4x TIM, RTC, WDG, ADC, CKOUT).
- `str710.resc`: Default Renode startup script.

## Hardware Configuration in `.repl` / `.resc`

All board-level hardware definitions (crystal frequency, external memories, pin wiring, and peripheral IRQs) belong in the board `.repl`, while firmware loading and runtime commands belong in `.resc`.

### 1. External Crystal / Oscillator (`prccu.baseOscillatorHz`)
`STR71x_PRCCU` defaults to a **16 MHz** crystal (`baseOscillatorHz: 16000000`). To match a board with a different HSE crystal (e.g., 4 MHz, 8 MHz, or 12 MHz), override it in your `.repl`:

```repl
prccu:
    baseOscillatorHz: 8000000
```

`STR71x_PRCCU` automatically recalculates PLL1, `RCCU_CFR`, `PCU_MDIVR`/`PCU_PDIVR`, `CurrentApb2ClockHz`, and notifies subscribed peripherals (`PeripheralClockChanged`).

### 2. External Memory Interface (EMI @ `0x60000000`)
`str710.repl` maps a 64 MB `emi_mem` region at `0x60000000`–`0x63FFFFFF`, which covers typical external memory layouts such as:
- **External Flash (EMI Bank 0)**: `0x60000000` – `0x603FFFFF` (4 MB, e.g., NVD sector at `0x6000E000–0x6000FFFF`)
- **External SRAM (EMI Bank 2)**: `0x62000000` – `0x6201FFFF` (128 KB)

If the target firmware issues **CFI / NOR Flash** erase/program command sequences to Bank 0, model Bank 0 as a NOR Flash peripheral instead of plain `MappedMemory`.

### 3. Board Bring-Up Checklist
When bringing up a real board firmware image (`.elf` / `.out`):
- **Boot Mode (`BOOTCR`)**: Verify whether execution starts from internal Flash (`0x00000000` / `0x40000000` with bootloader) or external Flash (`0x60000000`).
- **Display & Keypad**: Confirm whether the LCD uses GPIO bit-banging or an EMI chip-select bank, and map `IOPORT` pins accordingly.
- **USB Host (if present)**: STR710's internal `STR71x_USB` (`0xC0008000`) is **Device-only**; external USB Host controllers (such as Maxim `MAX3421E`) attach to `bspi0` or `bspi1` with a GPIO `CS#` and `XTI`/`EIC` interrupt.
- **Board Peripherals**: Map any external I2C EEPROM/RTC, CAN transceiver, or ADC channels used by the application.

## Simulation Performance & Accelerating Beyond Real Time

By default, Renode runs *as fast as possible* rather than locked 1:1 to wall-clock time. Heavy GPIO bit-banging runs slower than real time due to per-pin MMIO callbacks, whereas normal execution or `WFI` idle can match or exceed real-time speed.

To **accelerate virtual time (10x–100x+ faster than real time)** for long timers, RTC, or soak tests:

1. **Lower `PerformanceInMips`** (fewer instructions advance 1 virtual second):
   ```resc
   cpu PerformanceInMips 5
   ```
2. **Skip `WFI` idle time immediately**:
   ```resc
   emulation SetGlobalAdvanceImmediately true
   ```
3. **Run headless and step in blocks** (`--disable-gui --plain`):
   ```resc
   emulation RunFor "3600"
   ```
4. **Minimize MMIO/logging overhead**:
   - Silence noisy high-frequency peripheral logs (`logLevel 3 sysbus.ioport0`).
   - Increase global quantum when tight cross-bus sync isn't required (`emulation SetGlobalQuantum "0.001"`).
   - Remove or shorten busy-wait `delay_cycles()` in simulation builds.
