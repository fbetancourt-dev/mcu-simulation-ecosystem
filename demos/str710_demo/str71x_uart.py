# STMicroelectronics STR71x UART0 PythonPeripheral for Renode v1.17.0
# Base: 0xC0004000
# Registers: BR (0x00), TxBUFR (0x04), RxBUFR (0x08), CR (0x0C), IER (0x10), SR (0x14)

if request.IsInit:
    br = 0x0024
    cr = 0x0003
    ier = 0x0001
    sr = 0x0002 # TXE = 1 (Transmit Empty)
    rx_char = 0
elif request.IsRead:
    if request.Offset == 0x00:
        request.Value = br
    elif request.Offset == 0x04:
        request.Value = 0
    elif request.Offset == 0x08:
        request.Value = rx_char
        sr &= ~0x0001 # Clear RXNE upon reading RxBUFR
    elif request.Offset == 0x0C:
        request.Value = cr
    elif request.Offset == 0x10:
        request.Value = ier
    elif request.Offset == 0x14:
        request.Value = sr
    else:
        request.Value = 0
elif request.IsWrite:
    val = request.Value & 0xFFFF
    if request.Offset == 0x00:
        br = val
    elif request.Offset == 0x04:
        # Transmit Character
        ch = chr(val & 0xFF)
        sys.stdout.write(ch)
        sys.stdout.flush()
        sr |= 0x0002 # TXE = 1
    elif request.Offset == 0x0C:
        cr = val
    elif request.Offset == 0x10:
        ier = val
    elif request.Offset == 0x14:
        sr = val
