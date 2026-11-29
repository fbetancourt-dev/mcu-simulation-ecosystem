# STMicroelectronics STR71x XTI PythonPeripheral for Renode v1.17.0
# Base: 0xE0001000 (RM0002 Section 6)

if request.IsInit:
    xti_sr = 0x00
    xti_ctrl = 0x00
    xti_mr = 0x0000
    xti_tr = 0x0000
    xti_pr = 0x0000
elif request.IsRead:
    off = request.Offset
    if off == 0x1C:
        request.Value = xti_sr | (0x01 if (xti_pr & xti_mr) else 0x00)
    elif off == 0x24:
        request.Value = xti_ctrl
    elif off == 0x28:
        request.Value = (xti_mr >> 8) & 0xFF
    elif off == 0x2C:
        request.Value = xti_mr & 0xFF
    elif off == 0x30:
        request.Value = (xti_tr >> 8) & 0xFF
    elif off == 0x34:
        request.Value = xti_tr & 0xFF
    elif off == 0x38:
        request.Value = (xti_pr >> 8) & 0xFF
    elif off == 0x3C:
        request.Value = xti_pr & 0xFF
    else:
        request.Value = 0
elif request.IsWrite:
    off = request.Offset
    val = request.Value & 0xFF
    if off == 0x1C:
        xti_sr = val
    elif off == 0x24:
        xti_ctrl = val & 0x03
    elif off == 0x28:
        xti_mr = (xti_mr & 0x00FF) | (val << 8)
    elif off == 0x2C:
        xti_mr = (xti_mr & 0xFF00) | val
    elif off == 0x30:
        xti_tr = (xti_tr & 0x00FF) | (val << 8)
    elif off == 0x34:
        xti_tr = (xti_tr & 0xFF00) | val
    elif off == 0x38:
        xti_pr &= (val << 8) | 0x00FF
    elif off == 0x3C:
        xti_pr &= val | 0xFF00
