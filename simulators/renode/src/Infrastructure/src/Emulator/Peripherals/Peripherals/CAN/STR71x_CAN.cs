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

namespace Antmicro.Renode.Peripherals.CAN
{
    [AllowedTranslations(AllowedTranslation.ByteToDoubleWord | AllowedTranslation.WordToDoubleWord)]
    public class STR71x_CAN : BasicDoubleWordPeripheral, IKnownSize
    {
        public STR71x_CAN(IMachine machine) : base(machine)
        {
            IRQ = new GPIO();
            DefineRegisters();
            Reset();
        }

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
            for(var i = 0; i < msgRam.Length; i++)
            {
                Array.Clear(msgRam[i], 0, msgRam[i].Length);
            }
            IRQ.Unset();
        }

        public GPIO IRQ { get; }

        public long Size => 0x1000;

        private void RefreshInterruptStatus()
        {
            idr = 0;
            for(var i = 0; i < 32; i++)
            {
                if((msgRam[i][4] & 0x2000) != 0)
                {
                    idr = (ushort)(i + 1);
                    break;
                }
            }
            IRQ.Set((cr & 0x0002) != 0 && idr != 0);
        }

        private void ExecuteIfTransfer(int ifIdx)
        {
            var regs = ifIdx == 0 ? if1Regs : if2Regs;
            var msgNum = regs[0] & 0x3F;
            if(msgNum >= 1 && msgNum <= 32)
            {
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

                    // Handle TxRqst (CMR bit 2 or MCTRL TxRqst bit 8) on valid TX object
                    if((((cmr & 0x0004) != 0) || ((obj[4] & 0x0100) != 0)) && ((obj[3] & 0xA000) == 0xA000))
                    {
                        obj[4] &= unchecked((ushort)~0x0100); // Clear TxRqst
                        sr |= 0x0008; // TxOk
                        if((cr & 0x0080) != 0 && (testr & 0x0010) != 0) // CR.Test & LBack
                        {
                            // Find a valid RX mailbox matching arbitration & acceptance mask
                            var txId = ((uint)(obj[3] & 0x1FFF) << 16) | obj[2];
                            var txXtd = (obj[3] & 0x4000) != 0;
                            for(var rxIdx = 0; rxIdx < 32; rxIdx++)
                            {
                                if(rxIdx == (msgNum - 1))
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
                                        var mask = ((uint)(rxObj[1] & 0x1FFF) << 16) | rxObj[0];
                                        if(!txXtd && !rxXtd)
                                        {
                                            // Standard 11-bit ID lives in bits [28:18] of 29-bit ID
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
                                    var msgLst = (rxObj[4] & 0x8000) != 0 ? (ushort)0x4000 : (ushort)0x0000;
                                    rxObj[5] = obj[5];
                                    rxObj[6] = obj[6];
                                    rxObj[7] = obj[7];
                                    rxObj[8] = obj[8];
                                    rxObj[4] = (ushort)((rxObj[4] & ~0x000F) | (obj[4] & 0x000F) | 0x8000 | msgLst); // DLC + NewDat (+ MsgLst)
                                    sr |= 0x0010; // RxOk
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
                        RefreshInterruptStatus();
                    }
                    else if((cmr & 0x0010) != 0)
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
            }
            regs[0] &= unchecked((ushort)~0x8000);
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
                            regs[idx] = (ushort)val;
                            if(idx == 0)
                            {
                                ExecuteIfTransfer(ifIdx);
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
                        var v = (ushort)val;
                        if((v & 0x0001) == 0)
                        {
                            v &= unchecked((ushort)~0x0040);
                        }
                        cr = v;
                        IRQ.Set((cr & 0x0002) != 0 && idr != 0);
                    }, name: "CAN_CR")
                .WithReservedBits(16, 16);

            Registers.SR.Define(this)
                .WithValueField(0, 16,
                    valueProviderCallback: _ => sr,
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
                            btr = (ushort)val;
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
                            testr = (ushort)val;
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
                            brpe = (ushort)val;
                        }
                    }, name: "CAN_BRPE")
                .WithReservedBits(16, 16);

            DefineIfBlock(0, 0x20);
            DefineIfBlock(1, 0x80);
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
