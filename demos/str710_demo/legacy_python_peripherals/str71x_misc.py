# STMicroelectronics STR71x CAN, USB, ADC, RTC, WDG, XTI, HDLC PythonPeripherals
# Shared lightweight register contracts for Renode v1.17.0

if request.IsInit:
    regs = {}
    can_cr = 0x0001
    usb_cntr = 0x0003
    rtc_crl = 0x0020
    rtc_prll = 0x7FFF
    wdg_vr = 0x00FF
    wdg_cnt = 0x00FF
elif request.IsRead:
    off = request.Offset
    if off == 0x00:
        request.Value = regs.get(0x00, can_cr)
    elif off == 0x04:
        request.Value = regs.get(0x04, rtc_crl)
    elif off == 0x0C:
        request.Value = regs.get(0x0C, rtc_prll if 0x0C not in regs else regs[0x0C])
    else:
        request.Value = regs.get(off, 0)
elif request.IsWrite:
    off = request.Offset
    val = request.Value & 0xFFFF
    regs[off] = val
    if off == 0x00 and (val & 0x0020):  # ADC STR
        regs[0x10] = 0x07F8
        regs[0x14] = 0x0C00
        regs[0x18] = 0x03FF
        regs[0x1C] = 0x0FFF
        regs[0x00] = val | 0x0040
