# STMicroelectronics STR71x UART0..3 PythonPeripheral for Renode v1.17.0
# Bases: 0xC0004000, 0xC0005000, 0xC0006000, 0xC0007000

if request.IsInit:
    br = 0x0024
    cr = 0x0003
    ier = 0x0001
    sr = 0x0182
    gtr = 0x0000
    tor = 0x0000
    rx_fifo = []
elif request.IsRead:
    off = request.Offset
    reg = off & ~0x3
    length = getattr(request, 'Length', 4)
    val = 0
    if off & 0x2:
        val = 0
    elif reg == 0x00:
        val = br
    elif reg == 0x08:
        if len(rx_fifo) > 0:
            val = rx_fifo.pop(0)
        sr &= ~0x0800
        if len(rx_fifo) == 0:
            sr &= ~0x0001
    elif reg == 0x0C:
        val = cr
    elif reg == 0x10:
        val = ier
    elif reg == 0x14:
        val = sr | 0x0182
        if len(rx_fifo) > 0:
            val |= 0x0001
    elif reg == 0x18:
        val = gtr
    elif reg == 0x1C:
        val = tor
    request.Value = ((val >> 8) & 0xFF) if (length == 1 and (off & 1)) else (val & 0xFF if length == 1 else val)
elif request.IsWrite:
    off = request.Offset
    reg = off & ~0x3
    length = getattr(request, 'Length', 4)
    val = request.Value & 0xFFFF
    if off & 0x2:
        pass
    elif reg == 0x00:
        if length == 1:
            br = (br & 0x00FF) | ((val & 0xFF) << 8) if (off & 1) else (br & 0xFF00) | (val & 0xFF)
        else:
            br = val
    elif reg == 0x04:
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
    elif reg == 0x0C:
        cr = ((cr & 0x00FF) | ((val & 0xFF) << 8) if (off & 1) else (cr & 0xFF00) | (val & 0xFF)) if length == 1 else val
    elif reg == 0x10:
        ier = ((ier & 0x00FF) | ((val & 0xFF) << 8) if (off & 1) else (ier & 0xFF00) | (val & 0xFF)) if length == 1 else val
    elif reg == 0x18:
        gtr = val & 0x00FF
    elif reg == 0x1C:
        tor = val & 0x00FF
    elif reg == 0x20:
        sr |= 0x0182
    elif reg == 0x24:
        rx_fifo = []
        sr &= ~0x0801
