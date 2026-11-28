# STMicroelectronics STR71x I2C0..1 PythonPeripheral for Renode v1.17.0
# Bases: 0xC0001000, 0xC0002000 (UM0097)

if request.IsInit:
    cr = 0x0000
    sr1 = 0x0000
    sr2 = 0x0000
    ccr = 0x0000
    oar1 = 0x0000
    oar2 = 0x0000
    dr = 0x00C7
    eccr = 0x0000
elif request.IsRead:
    off = request.Offset
    if off == 0x00:
        request.Value = cr
    elif off == 0x04:
        request.Value = sr1
    elif off == 0x08:
        request.Value = sr2
    elif off == 0x0C:
        request.Value = ccr
    elif off == 0x10:
        request.Value = oar1
    elif off == 0x14:
        request.Value = oar2
    elif off == 0x18:
        request.Value = dr
    elif off == 0x1C:
        request.Value = eccr
    else:
        request.Value = 0
elif request.IsWrite:
    off = request.Offset
    val = request.Value & 0xFFFF
    if off == 0x00:
        cr = val
        sr2 &= ~0x0020
        if not (cr & 0x0020):
            sr1 = 0
            sr2 = 0
        elif cr & 0x0002:
            cr &= ~0x0002
            sr1 = 0
            sr2 = 0
        elif cr & 0x0008:
            sr1 |= 0x0093
    elif off == 0x0C:
        ccr = val
    elif off == 0x10:
        oar1 = val
    elif off == 0x14:
        oar2 = val
    elif off == 0x18:
        if cr & 0x0020:
            if sr1 & 0x0001:
                cr &= ~0x0008
                sr1 = (sr1 & ~0x0001) | 0x009A
                sr2 |= 0x0020
                dr = 0x00C7
            elif (val & 0xFF) == 0x0D:
                dr = 0x00C7
            elif (val & 0x01) == 0:
                dr = val
    elif off == 0x1C:
        eccr = val
