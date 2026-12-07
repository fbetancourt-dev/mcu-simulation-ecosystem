//
// Copyright (c) 2026 Francisco Betancourt
//
// This file is licensed under the MIT License.
//

using Antmicro.Renode.Core;
using Antmicro.Renode.Core.Structure.Registers;
using Antmicro.Renode.Logging;
using Antmicro.Renode.Peripherals.Bus;

namespace Antmicro.Renode.Peripherals.SPI
{
    public class SAME70_SPI : BasicDoubleWordPeripheral, IKnownSize
    {
        public SAME70_SPI(IMachine machine) : base(machine)
        {
            IRQ = new GPIO();
            DefineRegisters();
            Reset();
        }

        public override void Reset()
        {
            base.Reset();
            mr = 0;
            rdr = 0;
            sr = 0; // Reset value is 0 per DS60001527D §41.8.5
            imr = 0;
            for(int i = 0; i < 4; i++) csr[i] = 0;
            wpmr = 0;
            wpsr = 0;
            jedecState = 0;
            IRQ.Unset();
        }

        public long Size => 0x100;

        public GPIO IRQ { get; }

        private void UpdateInterrupts()
        {
            IRQ.Set((sr & imr) != 0);
        }

        private bool CheckWriteProtection(uint offset)
        {
            if((wpmr & 0x01u) != 0)
            {
                wpsr = 0x01u | ((offset & 0xFFFFu) << 8);
                this.Log(LogLevel.Warning, "ATSAME70 SPI: Write Protection violation at offset 0x{0:X4}", offset);
                return false;
            }
            return true;
        }

        private void DefineRegisters()
        {
            RegistersCollection.DefineRegister(0x00) // SPI_CR (WO)
                .WithValueField(0, 32, FieldMode.Write, writeCallback: (_, val) =>
                {
                    if((wpmr & (1u << 2)) != 0) // WPCREN
                    {
                        wpsr = (0x00u << 8) | 0x01u;
                        return;
                    }
                    uint v = (uint)val;
                    if((v & (1u << 7)) != 0) // SWRST
                    {
                        mr = 0;
                        rdr = 0;
                        sr = 0;
                        imr = 0;
                        for(int i = 0; i < 4; i++) csr[i] = 0;
                        jedecState = 0;
                        IRQ.Unset();
                        return;
                    }
                    if((v & (1u << 0)) != 0) // SPIEN
                    {
                        sr |= (SrSpiens | SrTdre | SrTxempty);
                    }
                    if((v & (1u << 1)) != 0) // SPIDIS
                    {
                        sr &= ~(SrSpiens | SrTdre | SrTxempty);
                    }
                    UpdateInterrupts();
                }, name: "SPI_CR");

            RegistersCollection.DefineRegister(0x04) // SPI_MR
                .WithValueField(0, 32,
                    valueProviderCallback: _ => mr,
                    writeCallback: (_, val) => { if(CheckWriteProtection(0x04)) mr = (uint)val & 0xFF0F00B7u; },
                    name: "SPI_MR");

            RegistersCollection.DefineRegister(0x08) // SPI_RDR (RO)
                .WithValueField(0, 32, FieldMode.Read, valueProviderCallback: _ =>
                {
                    uint v = rdr;
                    sr &= ~SrRdrf;
                    UpdateInterrupts();
                    return v;
                }, name: "SPI_RDR");

            RegistersCollection.DefineRegister(0x0C) // SPI_TDR (WO)
                .WithValueField(0, 32, FieldMode.Write, writeCallback: (_, val) =>
                {
                    if((sr & SrSpiens) == 0) return;
                    if((sr & SrRdrf) != 0)
                    {
                        sr |= (1u << 3); // OVRES
                    }
                    uint tx = (uint)val & 0xFFFFu;
                    uint pcs = ((mr & (1u << 1)) != 0) ? (((uint)val >> 16) & 0xFu) : ((mr >> 16) & 0xFu);
                    if((mr & (1u << 7)) != 0) // LLB (Local Loopback)
                    {
                        rdr = tx | (pcs << 16);
                        jedecState = 0;
                    }
                    else
                    {
                        byte b = (byte)(tx & 0xFFu);
                        if(b == 0x9Fu)
                        {
                            jedecState = 1;
                            rdr = 0xFFu | (pcs << 16);
                        }
                        else if(jedecState == 1)
                        {
                            rdr = 0xEFu | (pcs << 16);
                            jedecState = 2;
                        }
                        else if(jedecState == 2)
                        {
                            rdr = 0x40u | (pcs << 16);
                            jedecState = 3;
                        }
                        else if(jedecState == 3)
                        {
                            rdr = 0x18u | (pcs << 16);
                            jedecState = 0;
                        }
                        else
                        {
                            rdr = 0xFFu | (pcs << 16);
                        }
                    }
                    sr |= (SrRdrf | SrTdre | SrTxempty);
                    UpdateInterrupts();
                }, name: "SPI_TDR");

            RegistersCollection.DefineRegister(0x10) // SPI_SR (RO, OVRES RC)
                .WithValueField(0, 32, FieldMode.Read, valueProviderCallback: _ =>
                {
                    uint val = sr;
                    sr &= ~(1u << 3); // Clear OVRES on read per DS60001527D §41.8.5
                    UpdateInterrupts();
                    return val;
                }, name: "SPI_SR");

            RegistersCollection.DefineRegister(0x14) // SPI_IER
                .WithValueField(0, 32, FieldMode.Write, writeCallback: (_, v) =>
                {
                    if((wpmr & (1u << 1)) != 0) { wpsr = 0x01u | (0x14u << 8); return; }
                    imr |= (uint)v & 0x0000070Fu;
                    UpdateInterrupts();
                }, name: "SPI_IER");

            RegistersCollection.DefineRegister(0x18) // SPI_IDR
                .WithValueField(0, 32, FieldMode.Write, writeCallback: (_, v) =>
                {
                    if((wpmr & (1u << 1)) != 0) { wpsr = 0x01u | (0x18u << 8); return; }
                    imr &= ~((uint)v & 0x0000070Fu);
                    UpdateInterrupts();
                }, name: "SPI_IDR");

            RegistersCollection.DefineRegister(0x1C) // SPI_IMR
                .WithValueField(0, 32, FieldMode.Read, valueProviderCallback: _ => imr, name: "SPI_IMR");

            for(int i = 0; i < 4; i++)
            {
                int idx = i;
                RegistersCollection.DefineRegister(0x30 + idx * 4)
                    .WithValueField(0, 32,
                        valueProviderCallback: _ => csr[idx],
                        writeCallback: (_, val) => { if(CheckWriteProtection((uint)(0x30 + idx * 4))) csr[idx] = (uint)val; },
                        name: $"SPI_CSR{idx}");
            }

            RegistersCollection.DefineRegister(0xE4) // SPI_WPMR
                .WithValueField(0, 32,
                    valueProviderCallback: _ => wpmr,
                    writeCallback: (_, val) =>
                    {
                        uint v = (uint)val;
                        if(((v >> 8) & 0xFFFFFFu) == 0x535049u) // "SPI"
                        {
                            wpmr = v & 0x07u;
                        }
                        else if((wpmr & 0x07u) != 0)
                        {
                            wpsr = (0xE4u << 8) | 0x01u;
                        }
                    }, name: "SPI_WPMR");

            RegistersCollection.DefineRegister(0xE8) // SPI_WPSR (RC)
                .WithValueField(0, 32, FieldMode.Read, valueProviderCallback: _ =>
                {
                    uint v = wpsr;
                    wpsr = 0;
                    return v;
                }, name: "SPI_WPSR");

            RegistersCollection.DefineRegister(0xFC) // SPI_VERSION
                .WithValueField(0, 32, FieldMode.Read, valueProviderCallback: _ => 0x00000232u, name: "SPI_VERSION");
        }

        private const uint SrRdrf = 1u << 0;
        private const uint SrTdre = 1u << 1;
        private const uint SrTxempty = 1u << 9;
        private const uint SrSpiens = 1u << 16;

        private uint mr, rdr, sr, imr, wpmr, wpsr;
        private readonly uint[] csr = new uint[4];
        private int jedecState;
    }
}
