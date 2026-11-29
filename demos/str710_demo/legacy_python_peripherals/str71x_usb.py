# STMicroelectronics STR71x USB Full-Speed + 512B PMA PythonPeripheral for Renode v1.17.0
# Base: 0xC0008000 (PMA: +0x000..+0x3FF, USB regs: +0x800..+0x850)

if request.IsInit:
    cntr = 0x0003
    istr = 0x0000
    fnr = 0x0000
    daddr = 0x0000
    btable = 0x0000
    epr = [0] * 8
    pma = [0] * 256
elif request.IsRead:
    off = request.Offset
    if off < 0x400:
        if (off & 2) == 0:
            request.Value = pma[off >> 2]
        else:
            request.Value = 0
    elif off >= 0x800 and off < 0x820 and (off & 2) == 0:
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
    if off < 0x400:
        if (off & 2) == 0:
            pma[off >> 2] = val
    elif off == 0x840:
        old_cntr = cntr
        cntr = val
        if cntr & 0x0001:
            istr = 0
            daddr = 0
            btable = 0
            epr = [0] * 8
        elif (old_cntr & 0x0001) and (cntr & 0x0400):
            istr |= 0x0400
    elif off == 0x844:
        istr &= val
    elif not (cntr & 0x0003):
        if off >= 0x800 and off < 0x820 and (off & 2) == 0:
            ep = (off - 0x800) >> 2
            cur = epr[ep]
            rw = val & 0x070F
            toggle = (cur ^ val) & 0x7070
            rc_w0 = (cur & val) & 0x8080
            epr[ep] = rw | toggle | rc_w0
            if ((epr[ep] & 0x0030) == 0x0030) and (daddr & 0x0080):
                epr[ep] = (epr[ep] & ~0x0030) | 0x00A0
                istr = (istr & ~0x001F) | 0x8000 | ep
            else:
                active_ep = -1
                for i in range(8):
                    if epr[i] & 0x8080:
                        active_ep = i
                        break
                if active_ep >= 0:
                    istr = (istr & ~0x000F) | 0x8000 | active_ep
                else:
                    istr &= ~0x8000
        elif off == 0x84C:
            daddr = val & 0x00FF
        elif off == 0x850:
            btable = val & 0xFFF8
