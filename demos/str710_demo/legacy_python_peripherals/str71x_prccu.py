# STMicroelectronics STR71x PRCCU PythonPeripheral for Renode v1.17.0
# Base: 0xA0000000

if request.IsInit:
    bootcr = 0x00000000
    rccu_ccr = 0x00000000
    rccu_cfr = 0x00008008
    rccu_pll1cr = 0x00000007
    rccu_per = 0x0000001F
    rccu_smr = 0x00000001
    pcu_mdivr = 0x00000000
    pcu_pdivr = 0x00000000
    pcu_rstr = 0x00000000
    pcu_pll2cr = 0x00000000
    pcu_pwrcr = 0x00000000
elif request.IsRead:
    off = request.Offset
    if off == 0x00:
        request.Value = rccu_ccr
    elif off == 0x08:
        request.Value = rccu_cfr
    elif off == 0x18:
        request.Value = rccu_pll1cr
    elif off == 0x1C:
        request.Value = rccu_per
    elif off == 0x20:
        request.Value = rccu_smr
    elif off == 0x40:
        request.Value = pcu_mdivr
    elif off == 0x44:
        request.Value = pcu_pdivr
    elif off == 0x48:
        request.Value = pcu_rstr
    elif off == 0x4C:
        request.Value = pcu_pll2cr
    elif off == 0x50:
        request.Value = bootcr
    elif off == 0x54:
        request.Value = pcu_pwrcr
    else:
        request.Value = 0
elif request.IsWrite:
    off = request.Offset
    val = request.Value & 0xFFFFFFFF
    if off == 0x00:
        rccu_ccr = val
    elif off == 0x08:
        if (val & 0x1) and (not (rccu_cfr & 0x2) or ((rccu_pll1cr & 0x7) == 0x7)):
            val &= ~0x1
        rccu_cfr = (rccu_cfr & 0x0000800A) | (val & ~0x0000800A)
    elif off == 0x18:
        rccu_pll1cr = val
        if (val & 0x7) != 0x7:
            rccu_cfr |= 0x2
        else:
            rccu_cfr &= ~0x3
    elif off == 0x1C:
        rccu_per = val
    elif off == 0x20:
        rccu_smr = val & 0x0003
    elif off == 0x40:
        pcu_mdivr = val & 0x0003
    elif off == 0x44:
        pcu_pdivr = val & 0x0303
    elif off == 0x48:
        pcu_rstr = val & 0x0004
    elif off == 0x4C:
        pcu_pll2cr = val & 0x07FF
        if pcu_pll2cr & (1 << 7):
            pcu_pll2cr |= (1 << 15)
    elif off == 0x50:
        ro_bits = bootcr & 0x0070
        bootcr = (val & 0xFF8F) | ro_bits
    elif off == 0x54:
        pcu_pwrcr = val & 0xFFFF
