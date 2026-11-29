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

namespace Antmicro.Renode.Peripherals.CAN
{
    [AllowedTranslations(AllowedTranslation.ByteToDoubleWord | AllowedTranslation.WordToDoubleWord)]
    public class STR71x_CAN : BasicDoubleWordPeripheral, IKnownSize
    {
        public STR71x_CAN(IMachine machine, STR71x_APBBridge apb = null, int apbBit = -1) : base(machine)
        {
            this.apb = apb;
            this.apbBit = apbBit;
            IRQ = new GPIO();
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

        public override void Reset()
        {
            base.Reset();
            cr = 0x0001;
            sr = 0x0000;
            err = 0x0000;
            btr = 0x2301;
            idr = 0x0000;
            testr = 0x0000;
            brpe = 0x0000;
            Array.Clear(if1Regs, 0, if1Regs.Length);
            Array.Clear(if2Regs, 0, if2Regs.Length);
            if1Regs[0] = 0x0001;
            if2Regs[0] = 0x0001;
            if1Regs[2] = 0xFFFF;
            if1Regs[3] = 0xFFFF;
            if2Regs[2] = 0xFFFF;
            if2Regs[3] = 0xFFFF;
            for(var i = 0; i < msgRam.Length; i++)
            {
                Array.Clear(msgRam[i], 0, msgRam[i].Length);
            }
            statusInterruptPending = false;
            IRQ.Unset();
        }

        public GPIO IRQ { get; }

        public long Size => 0x1000;

        private void RefreshInterruptStatus()
        {
            idr = 0;
            if((cr & 0x0004) != 0 && statusInterruptPending) // SIE
            {
                idr = 0x8000;
            }
            else
            {
                for(var i = 0; i < 32; i++)
                {
                    if((msgRam[i][4] & 0x2000) != 0)
                    {
                        idr = (ushort)(i + 1);
                        break;
                    }
                }
            }
            var irqEnabled = (cr & 0x0002) != 0;
            IRQ.Set(irqEnabled && idr != 0);
        }

        private void ExecuteIfTransfer(int ifIdx)
        {
            var regs = ifIdx == 0 ? if1Regs : if2Regs;
            var rawMsgNum = regs[0] & 0x3F;
            // Per Bosch C_CAN, 0x00 maps to object 32; 0x21..0x3F map to 1..31
            var msgNum = rawMsgNum == 0 ? 32 : (rawMsgNum > 32 ? rawMsgNum - 32 : rawMsgNum);
            var obj = msgRam[msgNum - 1];
            var cmr = regs[1];
            var isWrite = (cmr & 0x0080) != 0;

            if(isWrite)
            {
                if((cmr & 0x0040) != 0) { obj[0] = regs[2]; obj[1] = regs[3]; } // Mask1/2
                if((cmr & 0x0020) != 0) { obj[2] = regs[4]; obj[3] = regs[5]; } // Arb1/2
                if((cmr & 0x0010) != 0) { obj[4] = regs[6]; }                   // Control
                if((cmr & 0x0002) != 0) { obj[5] = regs[7]; obj[6] = regs[8]; } // DataA1/2
                if((cmr & 0x0001) != 0) { obj[7] = regs[9]; obj[8] = regs[10]; }// DataB1/2

                // Handle TxRqst (CMR bit 2 or MCTRL TxRqst bit 8) on valid TX object (allow Test+LBack even during INIT)
                if((cmr & 0x0004) != 0)
                {
                    obj[4] |= 0x0100;
                }
                var canTransmit = (cr & 0x0001) == 0 || ((cr & 0x0080) != 0 && (testr & 0x0010) != 0);
                if(canTransmit && ((obj[4] & 0x0100) != 0) && ((obj[3] & 0xA000) == 0xA000))
                {
                    TransmitMessageObject(msgNum - 1);
                    RefreshInterruptStatus();
                }
                else if((cmr & 0x0010) != 0 || (cmr & 0x0004) != 0)
                {
                    RefreshInterruptStatus();
                }
            }
            else
            {
                if((cmr & 0x0040) != 0) { regs[2] = obj[0]; regs[3] = obj[1]; }
                if((cmr & 0x0020) != 0) { regs[4] = obj[2]; regs[5] = obj[3]; }
                if((cmr & 0x0010) != 0) { regs[6] = obj[4]; }
                if((cmr & 0x0002) != 0) { regs[7] = obj[5]; regs[8] = obj[6]; }
                if((cmr & 0x0001) != 0) { regs[9] = obj[7]; regs[10] = obj[8]; }
                if((cmr & 0x0008) != 0) // ClrIntPnd
                {
                    obj[4] &= unchecked((ushort)~0x2000);
                    RefreshInterruptStatus();
                }
                if((cmr & 0x0004) != 0) // NewDat clear on read
                {
                    obj[4] &= unchecked((ushort)~0x8000);
                }
            }
            regs[0] &= unchecked((ushort)~0x8000);
        }

        private void TransmitMessageObject(int objIdx)
        {
            var obj = msgRam[objIdx];
            obj[4] &= unchecked((ushort)~0x8100); // Clear TxRqst & NewDat
            sr = (ushort)((sr & ~0x0007) | 0x0008); // TxOk, clear LEC (0 = No error)
            if((cr & 0x0004) != 0)
            {
                statusInterruptPending = true;
            }
            if((cr & 0x0080) != 0 && (testr & 0x0010) != 0) // CR.Test & LBack
            {
                sr = (ushort)((sr & ~0x0007) | 0x0010); // RxOk on valid loopback frame
                if((cr & 0x0004) != 0)
                {
                    statusInterruptPending = true;
                }
                var txId = ((uint)(obj[3] & 0x1FFF) << 16) | obj[2];
                var txXtd = (obj[3] & 0x4000) != 0;
                for(var rxIdx = 0; rxIdx < 32; rxIdx++)
                {
                    if(rxIdx == objIdx)
                    {
                        continue;
                    }
                    var rxObj = msgRam[rxIdx];
                    var isMsgVal = (rxObj[3] & 0x8000) != 0;
                    var isTxDir = (rxObj[3] & 0x2000) != 0;
                    if(isMsgVal && !isTxDir)
                    {
                        var rxXtd = (rxObj[3] & 0x4000) != 0;
                        var rxId = ((uint)(rxObj[3] & 0x1FFF) << 16) | rxObj[2];
                        var useMask = (rxObj[4] & 0x1000) != 0; // UMask
                        if(useMask)
                        {
                            var mXtd = (rxObj[1] & 0x8000) != 0;
                            if(mXtd && (txXtd != rxXtd))
                            {
                                continue;
                            }
                            var mDir = (rxObj[1] & 0x4000) != 0;
                            if(mDir && isTxDir)
                            {
                                continue;
                            }
                            var mask = ((uint)(rxObj[1] & 0x1FFF) << 16) | rxObj[0];
                            if(!txXtd || !rxXtd)
                            {
                                mask &= 0x1FFC0000u;
                            }
                            if(((txId ^ rxId) & mask) != 0)
                            {
                                continue;
                            }
                        }
                        else
                        {
                            if(txXtd != rxXtd)
                            {
                                continue;
                            }
                            var idMask = txXtd ? 0x1FFFFFFFu : 0x1FFC0000u;
                            if(((txId ^ rxId) & idMask) != 0)
                            {
                                continue;
                            }
                        }
                        var isEob = (rxObj[4] & 0x0080) != 0;
                        var alreadyNew = (rxObj[4] & 0x8000) != 0;
                        if(!isEob && alreadyNew)
                        {
                            continue; // FIFO slot occupied, advance to next matching object
                        }
                        var msgLst = alreadyNew ? (ushort)0x4000 : (ushort)0x0000;
                        rxObj[2] = obj[2];
                        rxObj[3] = (ushort)((rxObj[3] & ~0x5FFF) | (obj[3] & 0x5FFF));
                        rxObj[5] = obj[5];
                        rxObj[6] = obj[6];
                        rxObj[7] = obj[7];
                        rxObj[8] = obj[8];
                        rxObj[4] = (ushort)((rxObj[4] & ~0x000F) | (obj[4] & 0x000F) | 0x8000 | msgLst);
                        sr |= 0x0010; // RxOk
                        if((cr & 0x0004) != 0)
                        {
                            statusInterruptPending = true;
                        }
                        if((rxObj[4] & 0x0400) != 0) // RxIE
                        {
                            rxObj[4] |= 0x2000; // IntPnd
                        }
                        break;
                    }
                }
            }
            if((obj[4] & 0x0800) != 0) // TxIE
            {
                obj[4] |= 0x2000; // IntPnd
            }
        }

        private void DefineIfBlock(int ifIdx, long baseOffset)
        {
            var regs = ifIdx == 0 ? if1Regs : if2Regs;
            for(var i = 0; i < 11; i++)
            {
                var idx = i;
                var regOffset = baseOffset + (idx * 4);
                RegistersCollection.DefineRegister(regOffset)
                    .WithValueField(0, 16,
                        valueProviderCallback: _ => regs[idx],
                        writeCallback: (_, val) =>
                        {
                            if(idx == 0)
                            {
                                regs[0] = (ushort)(val & 0x003F);
                                ExecuteIfTransfer(ifIdx);
                            }
                            else
                            {
                                regs[idx] = (ushort)val;
                            }
                        }, name: $"CAN_IF{ifIdx + 1}_0x{regOffset:X2}")
                    .WithReservedBits(16, 16);
            }
        }

        private void DefineRegisters()
        {
            Registers.CR.Define(this)
                .WithValueField(0, 16,
                    valueProviderCallback: _ => cr,
                    writeCallback: (_, val) =>
                    {
                        var oldCr = cr;
                        var v = (ushort)(val & 0x00EF);
                        if((v & 0x0001) == 0)
                        {
                            v &= unchecked((ushort)~0x0040);
                        }
                        if((v & 0x0080) == 0)
                        {
                            testr = 0;
                        }
                        cr = v;
                        if((oldCr & 0x0001) != 0 && (cr & 0x0001) == 0)
                        {
                            for(var i = 0; i < 32; i++)
                            {
                                if(((msgRam[i][4] & 0x0100) != 0) && ((msgRam[i][3] & 0xA000) == 0xA000))
                                {
                                    TransmitMessageObject(i);
                                }
                            }
                        }
                        RefreshInterruptStatus();
                    }, name: "CAN_CR")
                .WithReservedBits(16, 16);

            Registers.SR.Define(this)
                .WithValueField(0, 16,
                    valueProviderCallback: _ =>
                    {
                        var curSr = sr;
                        if(statusInterruptPending)
                        {
                            statusInterruptPending = false;
                            RefreshInterruptStatus();
                        }
                        return curSr;
                    },
                    writeCallback: (_, val) =>
                    {
                        // TXOK (bit 3) and RXOK (bit 4) are rc_w0; LEC (bits 2:0) is writable; status bits [7:5] are read-only
                        var v = (ushort)val;
                        sr = (ushort)((sr & 0xFFE0u) | (sr & v & 0x0018u) | (v & 0x0007u));
                    }, name: "CAN_SR")
                .WithReservedBits(16, 16);

            Registers.ERR.Define(this)
                .WithValueField(0, 16, FieldMode.Read, valueProviderCallback: _ => err, name: "CAN_ERR")
                .WithReservedBits(16, 16);

            Registers.BTR.Define(this)
                .WithValueField(0, 16,
                    valueProviderCallback: _ => btr,
                    writeCallback: (_, val) =>
                    {
                        if((cr & 0x0041) == 0x0041)
                        {
                            btr = (ushort)(val & 0x7FFF);
                        }
                    }, name: "CAN_BTR")
                .WithReservedBits(16, 16);

            Registers.IDR.Define(this)
                .WithValueField(0, 16, FieldMode.Read, valueProviderCallback: _ => idr, name: "CAN_IDR")
                .WithReservedBits(16, 16);

            Registers.TESTR.Define(this)
                .WithValueField(0, 16,
                    valueProviderCallback: _ => testr,
                    writeCallback: (_, val) =>
                    {
                        if((cr & 0x0080) != 0)
                        {
                            testr = (ushort)(val & 0x007C);
                        }
                    }, name: "CAN_TESTR")
                .WithReservedBits(16, 16);

            Registers.BRPE.Define(this)
                .WithValueField(0, 16,
                    valueProviderCallback: _ => brpe,
                    writeCallback: (_, val) =>
                    {
                        if((cr & 0x0041) == 0x0041)
                        {
                            brpe = (ushort)(val & 0x000F);
                        }
                    }, name: "CAN_BRPE")
                .WithReservedBits(16, 16);

            DefineIfBlock(0, 0x20);
            DefineIfBlock(1, 0x80);

            DefineSummaryRegisterPair(0x100, "TR", 4, 0x0100);
            DefineSummaryRegisterPair(0x120, "ND", 4, 0x8000);
            DefineSummaryRegisterPair(0x140, "IP", 4, 0x2000);
            DefineSummaryRegisterPair(0x160, "MV", 3, 0x8000);
        }

        private void DefineSummaryRegisterPair(long baseOffset, string prefix, int wordIndex, ushort bitMask)
        {
            for(var half = 0; half < 2; half++)
            {
                var startObj = half * 16;
                RegistersCollection.DefineRegister(baseOffset + (half * 4))
                    .WithValueField(0, 16, FieldMode.Read,
                        valueProviderCallback: _ =>
                        {
                            ushort mask = 0;
                            for(var i = 0; i < 16; i++)
                            {
                                if((msgRam[startObj + i][wordIndex] & bitMask) != 0)
                                {
                                    mask |= (ushort)(1 << i);
                                }
                            }
                            return mask;
                        }, name: $"CAN_{prefix}{half + 1}R")
                    .WithReservedBits(16, 16);
            }
        }

        private readonly ushort[] if1Regs = new ushort[11];
        private readonly ushort[] if2Regs = new ushort[11];
        private readonly ushort[][] msgRam = CreateMessageRam();

        private ushort cr;
        private ushort sr;
        private ushort err;
        private ushort btr;
        private ushort idr;
        private ushort testr;
        private ushort brpe;
        private bool statusInterruptPending;

        private static ushort[][] CreateMessageRam()
        {
            var ram = new ushort[32][];
            for(var i = 0; i < 32; i++)
            {
                ram[i] = new ushort[10];
            }
            return ram;
        }

        private enum Registers : long
        {
            CR    = 0x00,
            SR    = 0x04,
            ERR   = 0x08,
            BTR   = 0x0C,
            IDR   = 0x10,
            TESTR = 0x14,
            BRPE  = 0x18,
        }
    }
}
