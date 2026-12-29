# MOS 6502 & WDC W65C02S Cores for Renode

Hardware-faithful 8-bit 65xx CPU models and Apple I peripherals for Renode (`1.17.0` / `1.17.1`).

## Directory Structure

- `core/Mos6502.cs` — **MOS Technology 6502 (NMOS)** (`CPU.Mos6502`, `Architecture => "6502"`).
  - All 256 opcodes (151 documented + 105 undocumented NMOS, toggleable via `EnableIllegalOpcodes`).
  - Toggleable BCD decimal mode (`decimalModeEnabled: false` for Ricoh 2A03 / NES compatibility while keeping `D` visible in `P`/`PHP`/`PLP`).
  - Authentic NMOS quirks: `JMP ($xxFF)` page-boundary wrap, `JSR` stack-overlap read ordering, RMW dummy writes, provisional page-cross reads, `SHA/SHX/SHY/TAS`, `ARR` BCD, `JAM/KIL`.
- `core/W65c02s.cs` — **WDC W65C02S (CMOS)** (`CPU.W65c02s`, `Architecture => "65c02"`).
  - Extends `Mos6502` with all CMOS instructions (`BRA`, `PHX/PLX`, `PHY/PLY`, `STZ`, `INC/DEC A`, `TRB/TSB`, `BIT #imm/zp,X/abs,X`, `(zp)`, `JMP (abs,X)`, `RMB0..7`, `SMB0..7`, `BBR0..7`, `BBS0..7`, `WAI`, `STP`).
  - Fixed `JMP ($xxFF)` page wrap, RMW dummy-read timing, CMOS BCD flags & extra cycle, and `FlagD` clearing on `IRQ`/`NMI`/`BRK`/warm `RESET` (while preserving `D` on the stack).
- `apple1/` — **Apple I Platform** (`apple1.repl`, `apple1.resc`, `Mc6821Pia.cs` at `$D010–$D013`).

## GPIO Pin Mapping (`OnGPIO`, Renode active-high convention)

| Pin | Signal | Behavior |
|---:|---|---|
| `0` | `IRQ` | Level-sensitive; polled at penultimate cycle (`CLI`/`SEI`/`PLP` use old `I`, `RTI` uses restored `I`). Wakes `W65c02s` `WAI` even when `I=1`. |
| `1` | `NMI` | Rising-edge triggered; wins over `IRQ` and supports vector hijacking prior to vector fetch. |
| `2` | `RESET` | Rising-edge triggered warm hardware reset (2 dummy PC reads, 3 stack reads, vector fetch `$FFFC/$FFFD`, clears `JAM`/`WAI`/`STP`). |
| `3` | `RDY` | Level-sensitive stall between instructions without advancing `ExecutedInstructions` or `CycleCount`. |
| `4` | `SO` | Rising-edge triggered; sets `FlagV` (`0x40`) before the next instruction. |

## Verification Summary

- **Klaus Dormann `6502_functional_test`**: PASS (`$3469`, `30,646,177` instructions, Renode 1.17.1).
- **Klaus Dormann `65C02_extended_opcodes_test`**: PASS (`$24F1`, `21,986,986` instructions, Renode 1.17.1).
- **SingleStepTests `6502/v1` (256 opcodes)**: `2,560,000 / 2,560,000` PASS (`0` reg/RAM/bus/cycle mismatches).
- **SingleStepTests `wdc65c02/v1` (254 populated opcodes)**: `2,530,025 / 2,540,000` PASS (`0` reg/RAM/cycle-count mismatches; `9,975` floating internal-cycle bus addresses on decimal `ADC #imm` / `SBC #imm`).
- **Bruce Clark Exhaustive BCD (`ADC` + `SBC`, `C=0/1`, valid & invalid)**: `262,144 / 262,144` PASS on both `Mos6502` and `W65c02s`.
- **Renode Snapshots (`Save`/`Load` `.sav`) & Apple I Woz Monitor**: PASS (`0` compiler warnings/errors on Renode 1.17.0 & 1.17.1).
