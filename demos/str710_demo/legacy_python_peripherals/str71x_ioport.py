# STMicroelectronics STR71x IOPORT0 PythonPeripheral for Renode v1.17.0
# Base: 0xE0003000
# Registers: PC0 (0x00), PC1 (0x04), PC2 (0x08), PD (0x0C)

if request.IsInit:
    pc0 = 0
    pc1 = 0
    pc2 = 0
    pd = (1 << 12) | (1 << 13) # SW0 and SW1 released (active low, pull-up = 1)
elif request.IsRead:
    if request.Offset == 0x00:
        request.Value = pc0
    elif request.Offset == 0x04:
        request.Value = pc1
    elif request.Offset == 0x08:
        request.Value = pc2
    elif request.Offset == 0x0C:
        request.Value = pd
    else:
        request.Value = 0
elif request.IsWrite:
    val = request.Value
    if request.Offset == 0x00:
        pc0 = val
    elif request.Offset == 0x04:
        pc1 = val
    elif request.Offset == 0x08:
        pc2 = val
    elif request.Offset == 0x0C:
        old_pd = pd
        pd = (val & 0x00000700) | (pd & ~0x00000700) # Only writeable LED pins
        # Check LED transitions
        if (old_pd & (1 << 8)) != (pd & (1 << 8)):
            state = "ON" if (pd & (1 << 8)) else "OFF"
            self.Log(LogLevel.Info, "[IOPORT0] GREEN LED (P0.8): %s" % state)
        if (old_pd & (1 << 9)) != (pd & (1 << 9)):
            state = "ON" if (pd & (1 << 9)) else "OFF"
            self.Log(LogLevel.Info, "[IOPORT0] RED LED (P0.9): %s" % state)
        if (old_pd & (1 << 10)) != (pd & (1 << 10)):
            state = "ON" if (pd & (1 << 10)) else "OFF"
            self.Log(LogLevel.Info, "[IOPORT0] BLUE LED (P0.10): %s" % state)
