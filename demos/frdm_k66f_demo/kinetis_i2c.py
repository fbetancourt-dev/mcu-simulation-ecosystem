# Kinetis I2C (I2C0) PythonPeripheral for Renode v1.17.0
# Emulates FXOS8700CQ virtual sensor @ 0x1D (WHO_AM_I = 0xC7)

if request.IsInit:
    i2c_a1 = 0
    i2c_f = 0
    i2c_c1 = 0
    i2c_s = 0x80 # TCF = 1
    i2c_d = 0
    i2c_c2 = 0
    slave_addr = 0
    reg_addr = 0
    addressing = False
elif request.IsRead:
    if request.Offset == 0x00:
        request.Value = i2c_a1
    elif request.Offset == 0x01:
        request.Value = i2c_f
    elif request.Offset == 0x02:
        request.Value = i2c_c1
    elif request.Offset == 0x03:
        request.Value = i2c_s
    elif request.Offset == 0x04: # I2C_D Read
        if slave_addr == 0x1D and reg_addr == 0x0D:
            request.Value = 0xC7 # FXOS8700CQ WHO_AM_I
        else:
            request.Value = i2c_d
        i2c_s |= (1 << 7) # TCF
        i2c_s &= ~(1 << 1) # Clear IICIF
    elif request.Offset == 0x05:
        request.Value = i2c_c2
    else:
        request.Value = 0
elif request.IsWrite:
    val = request.Value
    if request.Offset == 0x00:
        i2c_a1 = val
    elif request.Offset == 0x01:
        i2c_f = val
    elif request.Offset == 0x02: # C1
        i2c_c1 = val
        if val & (1 << 5): # MST
            i2c_s |= (1 << 5) # BUSY
            addressing = True
        else:
            i2c_s &= ~(1 << 5)
    elif request.Offset == 0x03: # S (W1C)
        if val & (1 << 1):
            i2c_s &= ~(1 << 1)
    elif request.Offset == 0x04: # D
        i2c_d = val
        if addressing:
            slave_addr = (val >> 1) & 0x7F
            addressing = False
            i2c_s &= ~(1 << 0) # RXAK = 0 (ACK)
            i2c_s |= (1 << 7) | (1 << 1) # TCF | IICIF
            self.Log(LogLevel.Info, '[Renode I2C0] Start Address 0x%02X -> ACK' % slave_addr)
        else:
            reg_addr = val
            i2c_s &= ~(1 << 0) # RXAK = 0 (ACK)
            i2c_s |= (1 << 7) | (1 << 1) # TCF | IICIF
            self.Log(LogLevel.Info, '[Renode I2C0] Reg Selected 0x%02X -> ACK' % reg_addr)
    elif request.Offset == 0x05:
        i2c_c2 = val
