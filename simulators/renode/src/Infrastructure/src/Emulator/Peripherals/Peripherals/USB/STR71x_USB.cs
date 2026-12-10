//
// Copyright (c) 2026 Antmicro / MCU Simulation Ecosystem
//
// This file is licensed under the MIT License.
// Full license text is available in 'licenses/MIT.txt'.
//
using System;

using Antmicro.Renode.Core;
using Antmicro.Renode.Core.Structure.Registers;
using Antmicro.Renode.Peripherals.Bus;
using Antmicro.Renode.Peripherals.Miscellaneous;
using Antmicro.Renode.Peripherals.Timers;
using Antmicro.Renode.Time;

namespace Antmicro.Renode.Peripherals.USB
{
    [AllowedTranslations(AllowedTranslation.ByteToDoubleWord | AllowedTranslation.WordToDoubleWord)]
    public class STR71x_USB : BasicDoubleWordPeripheral, IKnownSize
    {
        public STR71x_USB(IMachine machine, STR71x_APBBridge apb = null, int apbBit = -1, STR71x_PRCCU prccu = null, bool externalUsbClk = false) : base(machine)
        {
            this.apb = apb;
            this.apbBit = apbBit;
            this.prccu = prccu;
            this.externalUsbClk = externalUsbClk;
            IRQ = new GPIO();
            LowPriorityIRQ = new GPIO();
            sofTimer = new LimitTimer(
                machine.ClockSource,
                1000, // 1 ms USB Full-Speed SOF frame interval
                this,
                "STR71x_USB_SOF",
                limit: 1,
                direction: Direction.Ascending,
                workMode: WorkMode.Periodic,
                enabled: false,
                eventEnabled: true,
                autoUpdate: true);
            sofTimer.LimitReached += OnSofTick;
            DefineRegisters();
            Reset();
        }

        public override void WriteDoubleWord(long offset, uint value)
        {
            if(apb != null && apbBit >= 0 && !apb.IsPeripheralClockEnabled(apbBit))
            {
                return;
            }
            base.WriteDoubleWord(offset, value);
        }

        private readonly STR71x_APBBridge apb;
        private readonly int apbBit;
        private readonly STR71x_PRCCU prccu;
        private readonly bool externalUsbClk;

        public override void Reset()
        {
            base.Reset();
            sofTimer.Reset();
            cntr = 0x0003;
            istr = 0x0000;
            fnr = 0x0000;
            daddr = 0x0000;
            btable = 0x0000;
            Array.Clear(epr, 0, epr.Length);
            Array.Clear(pma, 0, pma.Length);
            UpdateInterrupts();
        }

        public GPIO IRQ { get; }
        public GPIO LowPriorityIRQ { get; }

        public long Size => 0x1000;

        private bool IsUsbClockEnabled()
        {
            if(prccu == null)
            {
                return true;
            }
            var pll2cr = prccu.ReadDoubleWord(0x4C); // PCU_PLL2CR
            var usbEn = (pll2cr & (1u << 8)) != 0;
            if(!usbEn)
            {
                return false;
            }
            var pll2Locked = (pll2cr & (1u << 15)) != 0;
            return pll2Locked || externalUsbClk;
        }

        private void OnSofTick()
        {
            if((cntr & 0x000B) != 0 || !IsUsbClockEnabled())
            {
                return;
            }
            fnr = (ushort)((fnr + 1) & 0x07FF);
            istr |= 0x0200; // SOF
            UpdateInterrupts();
        }

        private void UpdateInterrupts()
        {
            var nonCtrActive = (istr & (cntr & 0x7F00)) != 0;
            var ctrMaskEnabled = (cntr & 0x8000) != 0;
            var hpCtr = false;
            var lpCtr = false;
            if(ctrMaskEnabled)
            {
                for(var i = 0; i < 16; i++)
                {
                    if((epr[i] & 0x8080) != 0)
                    {
                        var epType = (epr[i] >> 9) & 0x03;
                        var epKind = (epr[i] & 0x0100) != 0;
                        if((epType == 2) || (epType == 0 && epKind))
                        {
                            hpCtr = true;
                        }
                        else
                        {
                            lpCtr = true;
                        }
                    }
                }
            }
            IRQ.Set(hpCtr);
            LowPriorityIRQ.Set(nonCtrActive || lpCtr);
        }

        private void DefineRegisters()
        {
            for(var i = 0; i < 256; i++)
            {
                var idx = i;
                RegistersCollection.DefineRegister(idx * 4)
                    .WithValueField(0, 16,
                        valueProviderCallback: _ => pma[idx],
                        writeCallback: (_, val) => pma[idx] = (ushort)val,
                        name: $"USB_PMA_{idx}")
                    .WithReservedBits(16, 16);
            }

            for(var i = 0; i < 16; i++)
            {
                var ep = i;
                RegistersCollection.DefineRegister(0x800 + (ep * 4))
                    .WithValueField(0, 16,
                        valueProviderCallback: _ => epr[ep],
                        writeCallback: (_, val) =>
                        {
                            if((cntr & 0x0003) != 0)
                            {
                                return;
                            }
                            var v = (ushort)val;
                            var cur = epr[ep];
                            var rw = (ushort)(v & 0x070F);
                            var ro = (ushort)(cur & 0x0800); // SETUP is read-only
                            var toggle = (ushort)((cur ^ v) & 0x7070);
                            var rcW0 = (ushort)((cur & v) & 0x8080);
                            epr[ep] = (ushort)(ro | rw | toggle | rcW0);

                            if(((epr[ep] & 0x0030) == 0x0030) && ((daddr & 0x0080) != 0) && ((cntr & 0x0008) == 0) && IsUsbClockEnabled())
                            {
                                // STAT_TX VALID -> NAK, toggle DTOG_TX (bit 6), assert CTR_TX (bit 7)
                                epr[ep] = (ushort)(((epr[ep] & ~0x0030) ^ 0x0040) | 0x00A0);
                                istr = (ushort)((istr & ~0x001F) | 0x8000 | ep); // DIR=0 (TX)
                            }
                            else
                            {
                                var activeEp = -1;
                                for(var j = 0; j < 16; j++)
                                {
                                    if((epr[j] & 0x8080) != 0)
                                    {
                                        activeEp = j;
                                        break;
                                    }
                                }
                                if(activeEp >= 0)
                                {
                                    var dirBit = (epr[activeEp] & 0x8000) != 0 ? (ushort)0x0010 : (ushort)0x0000;
                                    istr = (ushort)((istr & ~0x001F) | 0x8000 | dirBit | activeEp);
                                }
                                else
                                {
                                    istr &= unchecked((ushort)~0x801F);
                                }
                            }
                            UpdateInterrupts();
                        }, name: $"USB_EP{ep}R")
                    .WithReservedBits(16, 16);
            }

            Registers.CNTR.Define(this)
                .WithValueField(0, 16,
                    valueProviderCallback: _ => cntr,
                    writeCallback: (_, val) =>
                    {
                        var oldCntr = cntr;
                        cntr = (ushort)(val & 0xFF1F);
                        if((cntr & 0x0001) != 0)
                        {
                            istr = 0;
                            daddr = 0;
                            btable = 0;
                            Array.Clear(epr, 0, epr.Length);
                        }
                        else if((oldCntr & 0x0001) != 0)
                        {
                            istr |= 0x0400; // RESET
                        }
                        sofTimer.Enabled = (cntr & 0x000B) == 0;
                        UpdateInterrupts();
                    }, name: "USB_CNTR")
                .WithReservedBits(16, 16);

            Registers.ISTR.Define(this)
                .WithValueField(0, 16,
                    valueProviderCallback: _ => istr,
                    writeCallback: (_, val) =>
                    {
                        // CTR (bit 15), DIR (bit 4), and EP_ID (bits 3:0) are read-only; bits 14:8 are rc_w0
                        istr = (ushort)((istr & 0x801Fu) | (istr & (ushort)val & 0x7F00u));
                        UpdateInterrupts();
                    }, name: "USB_ISTR")
                .WithReservedBits(16, 16);

            Registers.FNR.Define(this)
                .WithValueField(0, 16, FieldMode.Read, valueProviderCallback: _ => fnr, name: "USB_FNR")
                .WithReservedBits(16, 16);

            Registers.DADDR.Define(this)
                .WithValueField(0, 16,
                    valueProviderCallback: _ => daddr,
                    writeCallback: (_, val) =>
                    {
                        if((cntr & 0x0003) == 0)
                        {
                            daddr = (ushort)(val & 0x00FF);
                        }
                    }, name: "USB_DADDR")
                .WithReservedBits(16, 16);

            Registers.BTABLE.Define(this)
                .WithValueField(0, 16,
                    valueProviderCallback: _ => btable,
                    writeCallback: (_, val) =>
                    {
                        if((cntr & 0x0003) == 0)
                        {
                            btable = (ushort)(val & 0xFFF8);
                        }
                    }, name: "USB_BTABLE")
                .WithReservedBits(16, 16);
        }

        private readonly LimitTimer sofTimer;
        private readonly ushort[] epr = new ushort[16];
        private readonly ushort[] pma = new ushort[256];
        private ushort cntr;
        private ushort istr;
        private ushort fnr;
        private ushort daddr;
        private ushort btable;

        private enum Registers : long
        {
            CNTR   = 0x840,
            ISTR   = 0x844,
            FNR    = 0x848,
            DADDR  = 0x84C,
            BTABLE = 0x850,
        }
    }
}
