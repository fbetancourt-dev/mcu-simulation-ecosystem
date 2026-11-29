//
// Copyright (c) 2026 Antmicro / MCU Simulation Ecosystem
//
// This file is licensed under the MIT License.
// Full license text is available in 'licenses/MIT.txt'.
//
// Silicon Limitations & Errata Notes (STR71xF Datasheet Rev 12 / RM0002):
// - No standalone Errata Sheet: STMicroelectronics integrated STR71x silicon
//   limitations into RM0002, the STR71xF Datasheet, and AN1782 / AN2100 / Flash manual.
// - HDLC: removed from later RM0002 revisions due to silicon issues (inverted REN/TEN, FM0/Manchester).
// - I2C/BSPI/HDLC Mux (Datasheet Sec. 3.1): I2C0 shares pins with HDLC (P1.13/P1.14);
//   I2C1 is muxed with BSPI (at most 2x SPI + 1x I2C or 1x SPI + 2x I2C active at once).
// - JTAG Recovery: if firmware repurposes JTAG pins, recovery requires an alternate BOOT mode or holding RESET.
//
using System;

using Antmicro.Renode.Core;
using Antmicro.Renode.Core.Structure.Registers;
using Antmicro.Renode.Logging;
using Antmicro.Renode.Peripherals.Bus;

namespace Antmicro.Renode.Peripherals.Miscellaneous
{
    [AllowedTranslations(AllowedTranslation.ByteToDoubleWord | AllowedTranslation.WordToDoubleWord)]
    public class STR71x_APBBridge : BasicDoubleWordPeripheral, IKnownSize
    {
        public STR71x_APBBridge(IMachine machine, uint busBaseAddress = 0xC0000000) : base(machine)
        {
            this.busBaseAddress = busBaseAddress;
            DefineRegisters();
            Reset();
        }

        public event Action<uint> ClockGatingChanged;

        public override void Reset()
        {
            base.Reset();
            ckdis = 0;
            swres = 0;
            ClockGatingChanged?.Invoke(0);
        }

        public bool IsPeripheralClockEnabled(int bitIndex)
        {
            return (ckdis & (1u << bitIndex)) == 0;
        }

        public long Size => 0x1000;

        private ulong? GetResetTargetAddress(int bit)
        {
            if(busBaseAddress == 0xC0000000)
            {
                switch(bit)
                {
                case 0: return 0xC0001000ul;  // I2C0
                case 1: return 0xC0002000ul;  // I2C1
                case 3: return 0xC0004000ul;  // UART0
                case 4: return 0xC0005000ul;  // UART1
                case 5: return 0xC0006000ul;  // UART2
                case 6: return 0xC0007000ul;  // UART3
                case 7: return 0xC0008000ul;  // USB
                case 8: return 0xC0009000ul;  // CAN
                case 9: return 0xC000A000ul;  // BSPI0
                case 10: return 0xC000B000ul; // BSPI1
                case 13: return 0xC000E000ul; // HDLC
                default: return null;
                }
            }
            if(busBaseAddress == 0xE0000000)
            {
                switch(bit)
                {
                case 0: return 0xE0001000ul;  // XTI
                case 2: return 0xE0003000ul;  // IOPORT0
                case 3: return 0xE0004000ul;  // IOPORT1
                case 4: return 0xE0005000ul;  // IOPORT2
                case 6: return 0xE0007000ul;  // ADC
                case 7: return 0xE0008000ul;  // CKOUT
                case 8: return 0xE0009000ul;  // TIM0
                case 9: return 0xE000A000ul;  // TIM1
                case 10: return 0xE000B000ul; // TIM2
                case 11: return 0xE000C000ul; // TIM3
                case 12: return 0xE000D000ul; // RTC
                case 14: return 0xFFFFF800ul; // EIC (RM0002 Table 55)
                default: return null;
                }
            }
            return busBaseAddress + ((ulong)bit * 0x1000ul);
        }

        private void ApplySoftwareResets(uint newSwres)
        {
            var rising = newSwres & ~swres;
            if(rising == 0)
            {
                return;
            }
            var sysbus = machine.GetSystemBus(this);
            for(var bit = 0; bit < 16; bit++)
            {
                if((rising & (1u << bit)) == 0)
                {
                    continue;
                }
                var targetAddr = GetResetTargetAddress(bit);
                if(!targetAddr.HasValue)
                {
                    continue;
                }
                var registered = sysbus.WhatIsAt(targetAddr.Value);
                if(registered != null && registered.Peripheral != this)
                {
                    this.Log(LogLevel.Debug, "SWRES resetting peripheral at 0x{0:X}", targetAddr.Value);
                    registered.Peripheral.Reset();
                }
            }
        }

        private void DefineRegisters()
        {
            Registers.CKDIS.Define(this)
                .WithValueField(0, 32,
                    valueProviderCallback: _ => ckdis,
                    writeCallback: (_, val) =>
                    {
                        ckdis = (uint)val & 0xFFFFu;
                        ClockGatingChanged?.Invoke(ckdis);
                    }, name: "APB_CKDIS");

            Registers.SWRES.Define(this)
                .WithValueField(0, 32,
                    valueProviderCallback: _ => swres,
                    writeCallback: (_, val) =>
                    {
                        var v = (uint)val & 0xFFFFu;
                        ApplySoftwareResets(v);
                        swres = v;
                    }, name: "APB_SWRES");
        }

        private readonly uint busBaseAddress;
        private uint ckdis;
        private uint swres;

        private enum Registers : long
        {
            CKDIS = 0x10,
            SWRES = 0x14,
        }
    }
}
