# Kinetis DSPI (SPI0) PythonPeripheral for Renode v1.17.0
# Supports Loopback and JEDEC ID (0x9F -> 0xEF 0x40 0x18)

if request.IsInit:
    mcr = 0x4001
    sr = (1 << 25) # SR_TFFF (TX FIFO Not Full / Ready)
    popr = 0
    rser = 0
    jedec_state = 0
elif request.IsRead:
    if request.Offset == 0x00: # MCR
        request.Value = mcr
    elif request.Offset == 0x2C: # SR
        request.Value = sr
    elif request.Offset == 0x30: # RSER
        request.Value = rser
    elif request.Offset == 0x38: # POPR
        request.Value = popr
        sr &= ~(1 << 17) # RFDF cleared upon reading POPR
    else:
        request.Value = 0
elif request.IsWrite:
    val = request.Value
    if request.Offset == 0x00: # MCR
        mcr = val
        if val & (1 << 11): # CLR_TXF
            sr |= (1 << 25)
        if val & (1 << 10): # CLR_RXF
            sr &= ~(1 << 17)
    elif request.Offset == 0x2C: # SR (W1C)
        sr &= ~val
    elif request.Offset == 0x30: # RSER
        rser = val
    elif request.Offset == 0x34: # PUSHR
        tx_byte = val & 0xFF
        if tx_byte == 0x9F:
            jedec_state = 1
            popr = 0x00
        elif jedec_state == 1:
            popr = 0xEF # Winbond Manufacturer ID
            jedec_state = 2
        elif jedec_state == 2:
            popr = 0x40 # Memory Type
            jedec_state = 3
        elif jedec_state == 3:
            popr = 0x18 # Capacity 128Mb
            jedec_state = 0
        else:
            popr = tx_byte # Loopback

        sr |= (1 << 31) | (1 << 17) | (1 << 25) # TCF, RFDF, TFFF
        self.Log(LogLevel.Info, '[Renode SPI0] Transfer TX=0x%02X -> RX=0x%02X (TCF=1, RFDF=1)' % (tx_byte, popr))
