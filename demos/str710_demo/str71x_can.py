# STMicroelectronics STR71x Bosch C_CAN PythonPeripheral for Renode v1.17.0
# Base: 0xC0009000 (RM0002 Table 30 + IF1/IF2 Message RAM)

if request.IsInit:
    can_cr = 0x0001
    can_sr = 0x0000
    can_err = 0x0000
    can_btr = 0x2301
    can_idr = 0x0000
    can_testr = 0x0000
    can_brpe = 0x0000
    if_regs = [{0x20: 0, 0x24: 0, 0x28: 0, 0x2C: 0, 0x30: 0, 0x34: 0, 0x38: 0, 0x3C: 0, 0x40: 0, 0x44: 0, 0x48: 0},
               {0x80: 0, 0x84: 0, 0x88: 0, 0x8C: 0, 0x90: 0, 0x94: 0, 0x98: 0, 0x9C: 0, 0xA0: 0, 0xA4: 0, 0xA8: 0}]
    msg_ram = [[0] * 10 for _ in range(32)]
elif request.IsRead:
    off = request.Offset
    if off == 0x00:
        request.Value = can_cr
    elif off == 0x04:
        request.Value = can_sr
    elif off == 0x08:
        request.Value = can_err
    elif off == 0x0C:
        request.Value = can_btr
    elif off == 0x10:
        request.Value = can_idr
    elif off == 0x14:
        request.Value = can_testr
    elif off == 0x18:
        request.Value = can_brpe
    elif off in if_regs[0]:
        request.Value = if_regs[0][off]
    elif off in if_regs[1]:
        request.Value = if_regs[1][off]
    else:
        request.Value = 0
elif request.IsWrite:
    off = request.Offset
    val = request.Value & 0xFFFF
    if off == 0x00:
        if not (val & 0x0001):
            val &= ~0x0040
        can_cr = val
    elif off == 0x0C:
        if (can_cr & 0x0041) == 0x0041:
            can_btr = val
    elif off == 0x14:
        if can_cr & 0x0080:
            can_testr = val
    elif off == 0x18:
        if (can_cr & 0x0041) == 0x0041:
            can_brpe = val
    elif off in if_regs[0] or off in if_regs[1]:
        idx = 0 if off < 0x80 else 1
        base = 0x20 if idx == 0 else 0x80
        if_regs[idx][off] = val
        if off == base:
            msg_num = val & 0x3F
            if 1 <= msg_num <= 32:
                obj = msg_ram[msg_num - 1]
                cmr = if_regs[idx][base + 0x04]
                if cmr & 0x0080:
                    for i, roff in enumerate([0x08, 0x0C, 0x10, 0x14, 0x18, 0x1C, 0x20, 0x24, 0x28]):
                        obj[i] = if_regs[idx][base + roff]
                else:
                    for i, roff in enumerate([0x08, 0x0C, 0x10, 0x14, 0x18, 0x1C, 0x20, 0x24, 0x28]):
                        if_regs[idx][base + roff] = obj[i]
            if_regs[idx][base] &= ~0x8000
