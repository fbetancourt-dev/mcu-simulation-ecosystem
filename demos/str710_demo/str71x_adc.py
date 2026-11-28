# STMicroelectronics STR71x ADC12 PythonPeripheral for Renode v1.17.0
# Base: 0xE0007000 (RM0002)

if request.IsInit:
    csr = 0x0000
    cpr = 0x0000
    data = [0, 0, 0, 0]
elif request.IsRead:
    off = request.Offset
    if off == 0x00:
        request.Value = csr
    elif off == 0x04:
        request.Value = cpr
    elif off == 0x10:
        request.Value = data[0]
    elif off == 0x14:
        request.Value = data[1]
    elif off == 0x18:
        request.Value = data[2]
    elif off == 0x1C:
        request.Value = data[3]
    else:
        request.Value = 0
elif request.IsWrite:
    off = request.Offset
    val = request.Value & 0xFFFF
    if off == 0x00:
        csr = val
        if csr & 0x0020:
            data = [0x07F8, 0x0C00, 0x03FF, 0x0FFF]
            csr |= 0x0040
    elif off == 0x04:
        cpr = val
