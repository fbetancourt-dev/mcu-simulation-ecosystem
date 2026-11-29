# STMicroelectronics STR71x BSPI0..1 PythonPeripheral for Renode v1.17.0
# Bases: 0xC000A000, 0xC000B000

if request.IsInit:
    csr1 = 0x0000
    csr2 = 0x0000
    clk = 0x0000
    rx_fifo = []
    csr2_latched = False
elif request.IsRead:
    off = request.Offset
    if off == 0x00:
        if len(rx_fifo) > 0:
            request.Value = rx_fifo.pop(0)
            csr2 &= ~0x0C
            if csr2_latched:
                csr2 &= ~0x20
                csr2_latched = False
            if len(rx_fifo) == 0:
                csr2 &= ~0x10
        else:
            request.Value = 0
    elif off == 0x08:
        request.Value = csr1
    elif off == 0x0C:
        csr2_latched = True
        request.Value = csr2
    elif off == 0x10:
        request.Value = clk
    else:
        request.Value = 0
elif request.IsWrite:
    off = request.Offset
    val = request.Value & 0xFFFF
    if off == 0x04:
        if csr1 & 0x0001:
            if val == 0x9F:
                rx_fifo = [0xEF, 0x40, 0x18]
                csr2 |= 0x10
            elif len(rx_fifo) < 10:
                rx_fifo.append(val)
                csr2 |= 0x10
                if len(rx_fifo) == 10:
                    csr2 |= 0x0C
            else:
                csr2 |= 0x20
    elif off == 0x08:
        csr1 = val
        if not (csr1 & 0x0001):
            rx_fifo = []
            csr2 &= ~0x3C
    elif off == 0x10:
        clk = val
