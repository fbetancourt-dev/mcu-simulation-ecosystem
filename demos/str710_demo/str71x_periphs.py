# STMicroelectronics STR71x Peripherals (EIC, TIM0, BSPI0, I2C0, CAN, USB)
# PythonPeripheral for Renode v1.17.0

if request.IsInit:
    eic_icr = 1
    eic_ier = 0
    eic_ipr = 0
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
    elif request.Offset == 0x20: # EIC_IER
        request.Value = eic_ier
    elif request.Offset == 0x40: # EIC_IPR
        request.Value = eic_ipr
    elif request.Offset == 0x18: # EIC_IVR
        request.Value = 0x00000000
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
    elif request.Offset == 0x20:
        eic_ier = val
    elif request.Offset == 0x40:
        eic_ipr &= ~val # W1C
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
