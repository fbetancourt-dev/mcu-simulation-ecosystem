# STMicroelectronics STR71x WDG PythonPeripheral for Renode v1.17.0
# Base: 0xE000E000 (RM0002 Section 7)

if request.IsInit:
    wdg_cr = 0x0000
    wdg_pr = 0x0000
    wdg_vr = 0x00FF
    wdg_cnt = 0x00FF
    wdg_sr = 0x0000
    wdg_mr = 0x0000
    wdg_armed = False
elif request.IsRead:
    off = request.Offset
    if off == 0x00:
        request.Value = wdg_cr
    elif off == 0x04:
        request.Value = wdg_pr
    elif off == 0x08:
        request.Value = wdg_vr
    elif off == 0x0C:
        if (wdg_cr & 0x0003) != 0:
            if wdg_cnt > 0:
                wdg_cnt -= 1
            if wdg_cnt == 0:
                wdg_sr |= 0x0001
                if (wdg_cr & 0x0002) and not (wdg_cr & 0x0001):
                    wdg_cnt = wdg_vr
        request.Value = wdg_cnt
    elif off == 0x10:
        request.Value = wdg_sr
    elif off == 0x14:
        request.Value = wdg_mr
    else:
        request.Value = 0  # WDG_KR is write-only
elif request.IsWrite:
    off = request.Offset
    val = request.Value & 0xFFFF
    if off == 0x00:
        sticky_we = wdg_cr & 0x0001
        wdg_cr = (val & 0x0003) | sticky_we
        if val & 0x0002:
            wdg_cnt = wdg_vr
    elif off == 0x04:
        wdg_pr = val & 0x00FF
    elif off == 0x08:
        wdg_vr = val
        wdg_cnt = val
    elif off == 0x10:
        wdg_sr &= val  # rc_w0
    elif off == 0x14:
        wdg_mr = val
    elif off == 0x18:
        if not (wdg_cr & 0x0001):
            wdg_armed = False
        elif val == 0xA55A:
            wdg_armed = True
        elif val == 0x5AA5 and wdg_armed:
            wdg_armed = False
            wdg_cnt = wdg_vr
        else:
            wdg_armed = False
