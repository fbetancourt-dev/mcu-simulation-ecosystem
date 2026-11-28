# STMicroelectronics STR71x Peripherals (EIC, TIM0, BSPI0, I2C0, CAN, USB)
# PythonPeripheral for Renode v1.17.0

if request.IsInit:
    eic_icr = 1
    eic_cicr = 0
    eic_cipr = 0
    eic_ivr = 0
    eic_fir = 0
    eic_ier = 0
    eic_ipr = 0
    eic_sir = [0] * 32
    eic_prio_stack = [0] * 16
    eic_cicr_stack = [0] * 16
    eic_sp = 0
    bspi_rx = 0
    jedec_state = 0
    i2c_dr = 0xC7
    can_cr = 0
    can_testr = 0
    usb_cntr = 0
elif request.IsRead:
    # EIC Registers (Offset 0xF800 relative to 0xE0000000 or base 0xE000F800)
    if request.Offset == 0x00: # EIC_ICR
        request.Value = eic_icr
    elif request.Offset == 0x04: # EIC_CICR
        request.Value = eic_cicr
    elif request.Offset == 0x08: # EIC_CIPR
        request.Value = eic_cipr
    elif request.Offset == 0x18: # EIC_IVR
        active = eic_ipr & eic_ier
        best_ch = -1
        best_prio = 0
        for ch in range(32):
            if active & (1 << ch):
                prio = eic_sir[ch] & 0xF
                if prio > best_prio or (prio == best_prio and ch > best_ch):
                    best_prio = prio
                    best_ch = ch
        if (eic_icr & 1) and best_ch >= 0 and best_prio > (eic_cipr & 0xF):
            if eic_sp < 16:
                eic_prio_stack[eic_sp] = eic_cipr & 0xF
                eic_cicr_stack[eic_sp] = eic_cicr & 0x1F
                eic_sp += 1
            eic_cicr = best_ch
            eic_cipr = best_prio
            offset_val = (eic_sir[best_ch] >> 16) & 0xFFFF
            eic_ivr = (eic_ivr & 0xFFFF0000) | offset_val
        request.Value = eic_ivr
    elif request.Offset == 0x1C: # EIC_FIR
        request.Value = eic_fir
    elif request.Offset == 0x20: # EIC_IER
        request.Value = eic_ier
    elif request.Offset == 0x40: # EIC_IPR
        request.Value = eic_ipr
    elif 0x60 <= request.Offset <= 0xDC:
        ch = (request.Offset - 0x60) // 4
        request.Value = eic_sir[ch] if ch < 32 else 0
    # BSPI0 (relative to 0xC0007000)
    elif request.Offset == 0x00: # BSPI0_RxR
        request.Value = bspi_rx
    elif request.Offset == 0x14: # I2C0_DR
        request.Value = i2c_dr
    else:
        request.Value = 0
elif request.IsWrite:
    val = request.Value
    if request.Offset == 0x00:
        eic_icr = val
    elif request.Offset == 0x08:
        eic_cipr = val & 0xF
        if eic_cipr == 0:
            eic_sp = 0
    elif request.Offset == 0x18:
        eic_ivr = val
    elif request.Offset == 0x1C:
        eic_fir = (eic_fir & ~0xC) | (val & 0xC)
        eic_fir &= ~(val & 0x3)
    elif request.Offset == 0x20:
        eic_ier = val
    elif request.Offset == 0x40:
        eic_ipr &= ~val # W1C
        if (eic_icr & 1) and eic_sp > 0 and (val & (1 << (eic_cicr & 0x1F))):
            eic_sp -= 1
            eic_cipr = eic_prio_stack[eic_sp]
            eic_cicr = eic_cicr_stack[eic_sp]
    elif 0x60 <= request.Offset <= 0xDC:
        ch = (request.Offset - 0x60) // 4
        if ch < 32:
            eic_sir[ch] = val
    elif request.Offset == 0x04: # BSPI0_TxR
        tx = val & 0xFF
        if tx == 0x9F:
            bspi_rx = 0xEF # Winbond JEDEC ID
        elif bspi_rx == 0xEF:
            bspi_rx = 0x40
        elif bspi_rx == 0x40:
            bspi_rx = 0x18
        else:
            bspi_rx = tx # Loopback
