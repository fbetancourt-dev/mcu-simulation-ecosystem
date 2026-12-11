//
// Copyright (c) 2026 Antmicro / MCU Simulation Ecosystem
//
// This file is licensed under the MIT License.
// Full license text is available in 'licenses/MIT.txt'.
//
using System;

using Antmicro.Renode.Core;
using Antmicro.Renode.Core.Structure.Registers;
using Antmicro.Renode.Logging;
using Antmicro.Renode.Peripherals.Bus;
using Antmicro.Renode.Peripherals.Memory;

namespace Antmicro.Renode.Peripherals.MemoryControllers
{
    [AllowedTranslations(AllowedTranslation.ByteToDoubleWord | AllowedTranslation.WordToDoubleWord)]
    public class STR71x_EMI : BasicDoubleWordPeripheral, IKnownSize
    {
        public STR71x_EMI(IMachine machine, MappedMemory bank0 = null, MappedMemory bank1 = null, MappedMemory bank2 = null, MappedMemory bank3 = null) : base(machine)
        {
            banks[0] = bank0;
            banks[1] = bank1;
            banks[2] = bank2;
            banks[3] = bank3;
            DefineRegisters();
            Reset();
        }

        public event Action<int, bool> BankEnableChanged;

        public override void Reset()
        {
            base.Reset();
            bcon[0] = 0x803D;
            bcon[1] = 0x003D;
            bcon[2] = 0x003E;
            bcon[3] = 0x003C;
            for(var i = 0; i < BankCount; i++)
            {
                ApplyBankBusGating(i, IsBankEnabled(i), notify: false);
            }
        }

        public long Size => 0x1000;

        public bool IsBankEnabled(int bank) => bank >= 0 && bank < BankCount && (bcon[bank] & BitBE) != 0;

        public bool IsAddressEnabled(uint address)
        {
            var bank = GetBankForAddress(address);
            return bank < 0 || IsBankEnabled(bank);
        }

        public void AttachBank(int bank, MappedMemory memory)
        {
            if(bank < 0 || bank >= BankCount)
            {
                return;
            }
            banks[bank] = memory;
            ApplyBankBusGating(bank, IsBankEnabled(bank), notify: false);
        }

        public int GetWaitStates(int bank) => (bank >= 0 && bank < BankCount) ? ((bcon[bank] >> 2) & 0x0F) : 0;

        public int GetTotalCycleLength(int bank) => GetWaitStates(bank) + 1;

        public int GetBusWidthBits(int bank) => (bank >= 0 && bank < BankCount) ? ((bcon[bank] & 0x03) == 1 ? 16 : 8) : 16;

        public bool IsBusSizeValid(int bank) => bank >= 0 && bank < BankCount && (bcon[bank] & 0x03) <= 1;

        public bool ValidateBankAccess(int bank, out string reason)
        {
            if(bank < 0 || bank >= BankCount)
            {
                reason = $"Invalid EMI bank index {bank}";
                return false;
            }
            if(!IsBankEnabled(bank))
            {
                reason = $"EMI bank {bank} is disabled (BCON{bank}.BE=0)";
                return false;
            }
            if(!IsBusSizeValid(bank))
            {
                reason = $"EMI bank {bank} has reserved B_SIZE encoding 0x{bcon[bank] & 0x03:X}";
                return false;
            }
            reason = null;
            return true;
        }

        public int GetBankForAddress(uint address)
        {
            for(var i = 0; i < BankCount; i++)
            {
                var bankBase = BankBaseAddress + ((uint)i * BankStride);
                if(address >= bankBase && address < bankBase + BankSize)
                {
                    return i;
                }
            }
            return -1;
        }

        public ulong GetAccessDurationNs(int bank, ulong emiClockHz)
        {
            if(emiClockHz == 0)
            {
                return 0;
            }
            var cycles = (ulong)GetTotalCycleLength(bank);
            return (cycles * 1000000000ul) / emiClockHz;
        }

        private void DefineRegisters()
        {
            for(var i = 0; i < BankCount; i++)
            {
                var idx = i;
                RegistersCollection.DefineRegister(idx * 4)
                    .WithValueField(0, 2,
                        valueProviderCallback: _ => (uint)(bcon[idx] & 0x03),
                        writeCallback: (_, val) =>
                        {
                            var bsize = (ushort)(val & 0x03);
                            if(bsize > 1)
                            {
                                this.Log(LogLevel.Warning, "EMI_BCON{0}: reserved B_SIZE encoding {1} written", idx, bsize);
                            }
                            bcon[idx] = (ushort)((bcon[idx] & ~0x0003) | bsize);
                        },
                        name: $"EMI_BCON{idx}_B_SIZE")
                    .WithValueField(2, 4,
                        valueProviderCallback: _ => (uint)((bcon[idx] >> 2) & 0x0F),
                        writeCallback: (_, val) =>
                        {
                            bcon[idx] = (ushort)((bcon[idx] & ~0x003C) | (((ushort)val & 0x0F) << 2));
                        },
                        name: $"EMI_BCON{idx}_C_LENGTH")
                    .WithReservedBits(6, 9)
                    .WithFlag(15,
                        valueProviderCallback: _ => (bcon[idx] & BitBE) != 0,
                        writeCallback: (_, val) =>
                        {
                            var wasEnabled = (bcon[idx] & BitBE) != 0;
                            if(val)
                            {
                                bcon[idx] |= BitBE;
                            }
                            else
                            {
                                bcon[idx] &= unchecked((ushort)~BitBE);
                            }
                            if(wasEnabled != val)
                            {
                                ApplyBankBusGating(idx, val, notify: true);
                            }
                        },
                        name: $"EMI_BCON{idx}_BE")
                    .WithReservedBits(16, 16);
            }
        }

        private void ApplyBankBusGating(int bank, bool enabled, bool notify)
        {
            var bankMem = banks[bank];
            if(bankMem != null)
            {
                var sysbus = machine.GetSystemBus(this);
                var bankBase = BankBaseAddress + ((uint)bank * BankStride);
                var current = sysbus.WhatIsAt(bankBase);
                if(enabled && current == null)
                {
                    sysbus.Register(bankMem, new BusPointRegistration(bankBase));
                }
                else if(!enabled && current != null && ReferenceEquals(current.Peripheral, bankMem))
                {
                    sysbus.UnregisterFromAddress(bankBase);
                }
            }
            if(notify)
            {
                if(!enabled)
                {
                    this.Log(LogLevel.Info, "EMI bank {0} disabled (BCON{0}.BE=0)", bank);
                }
                BankEnableChanged?.Invoke(bank, enabled);
            }
        }

        private readonly ushort[] bcon = new ushort[BankCount];
        private readonly MappedMemory[] banks = new MappedMemory[BankCount];

        private const int BankCount = 4;
        private const ushort BitBE = 0x8000;
        private const uint BankBaseAddress = 0x60000000;
        private const uint BankSize = 0x01000000;
        private const uint BankStride = 0x02000000;
    }
}
