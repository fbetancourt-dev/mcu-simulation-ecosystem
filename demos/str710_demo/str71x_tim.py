# STMicroelectronics STR71x TIM0..3 PythonPeripheral for Renode v1.17.0
# Bases: 0xE0009000, 0xE000A000, 0xE000B000, 0xE000C000 (RM0002 Table 55)

if request.IsInit:
    icar = 0x0000
    icbr = 0x0000
    ocar = 0x0000
    ocbr = 0x0000
    cntr = 0x0000
    cr1 = 0x0000
    cr2 = 0x0000
    sr = 0x0000
elif request.IsRead:
    off = request.Offset
    if off == 0x00:
        request.Value = icar
    elif off == 0x04:
        request.Value = icbr
    elif off == 0x08:
        request.Value = ocar
    elif off == 0x0C:
        request.Value = ocbr
    elif off == 0x10:
        if cr1 & 0x8000:
            prev = cntr
            cntr = (cntr + 17) & 0xFFFF
            if ((ocar - prev) & 0xFFFF) <= 17:
                sr |= (1 << 14)
            if ((ocbr - prev) & 0xFFFF) <= 17:
                sr |= (1 << 11)
            if cntr < prev:
                sr |= (1 << 13)
        request.Value = cntr
    elif off == 0x14:
        request.Value = cr1
    elif off == 0x18:
        request.Value = cr2
    elif off == 0x1C:
        request.Value = sr
    else:
        request.Value = 0
elif request.IsWrite:
    off = request.Offset
    val = request.Value & 0xFFFF
    if off == 0x08:
        ocar = val
    elif off == 0x0C:
        ocbr = val
    elif off == 0x10:
        cntr = 0xFFFC
    elif off == 0x14:
        cr1 = val
    elif off == 0x18:
        cr2 = val
    elif off == 0x1C:
        sr &= val  # rc_w0
