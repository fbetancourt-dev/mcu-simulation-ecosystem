# STMicroelectronics STR71x UART0..3 PythonPeripheral for Renode v1.17.0
# Bases: 0xC0004000, 0xC0005000, 0xC0006000, 0xC0007000

if request.IsInit:
    br = 0x0024
    cr = 0x0003
    ier = 0x0001
    sr = 0x0182
    rx_fifo = []
elif request.IsRead:
    off = request.Offset
    if off == 0x00:
        request.Value = br
    elif off == 0x08:
        if len(rx_fifo) > 0:
            request.Value = rx_fifo.pop(0)
        else:
            request.Value = 0
        sr &= ~0x0800
        if len(rx_fifo) == 0:
            sr &= ~0x0001
    elif off == 0x0C:
        request.Value = cr
    elif off == 0x10:
        request.Value = ier
    elif off == 0x14:
        val_sr = sr | 0x0182
        if len(rx_fifo) > 0:
            val_sr |= 0x0001
        request.Value = val_sr
    else:
        request.Value = 0
elif request.IsWrite:
    off = request.Offset
    val = request.Value & 0xFFFF
    if off == 0x00:
        br = val
    elif off == 0x04:
        if cr & 0x0080:
            ch = val & 0xFF
            if cr & 0x0400:
                if len(rx_fifo) < 64:
                    rx_fifo.append(ch)
                    sr |= 0x0001
                else:
                    sr |= 0x0800
            else:
                sys.stdout.write(chr(ch))
                sys.stdout.flush()
    elif off == 0x0C:
        cr = val
    elif off == 0x10:
        ier = val
    elif off == 0x20:
        sr |= 0x0182
    elif off == 0x24:
        rx_fifo = []
        sr &= ~0x0801
