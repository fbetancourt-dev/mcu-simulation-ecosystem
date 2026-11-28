# STMicroelectronics STR71x USB Full-Speed PythonPeripheral for Renode v1.17.0
# Base: 0xC0008000 (USB regs at +0x800..+0x850)

if request.IsInit:
    cntr = 0x0003
    istr = 0x0000
    fnr = 0x0000
    daddr = 0x0000
    btable = 0x0000
    epr = [0] * 8
elif request.IsRead:
    off = request.Offset
    if off >= 0x800 and off < 0x820 and (off & 3) == 0:
        request.Value = epr[(off - 0x800) >> 2]
    elif off == 0x840:
        request.Value = cntr
    elif off == 0x844:
        request.Value = istr
    elif off == 0x848:
        request.Value = fnr
    elif off == 0x84C:
        request.Value = daddr
    elif off == 0x850:
        request.Value = btable
    else:
        request.Value = 0
elif request.IsWrite:
    off = request.Offset
    val = request.Value & 0xFFFF
    if off == 0x840:
        cntr = val
        if cntr & 0x0001:
            istr = 0
            daddr = 0
            btable = 0
            epr = [0] * 8
    elif off == 0x844:
        istr &= val
    elif not (cntr & 0x0003):
        if off >= 0x800 and off < 0x820 and (off & 3) == 0:
            epr[(off - 0x800) >> 2] = val
        elif off == 0x84C:
            daddr = val & 0x00FF
        elif off == 0x850:
            btable = val & 0xFFF8
