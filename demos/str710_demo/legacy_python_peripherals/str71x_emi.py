# STMicroelectronics STR71x EMI Controller PythonPeripheral for Renode v1.17.0
# Base: 0x6C000000 (BCON0..3)

if request.IsInit:
    bcon = [0, 0, 0, 0]
elif request.IsRead:
    reg = request.Offset & ~0x3
    request.Value = bcon[reg >> 2] if reg <= 0x0C else 0
elif request.IsWrite:
    reg = request.Offset & ~0x3
    if reg <= 0x0C:
        bcon[reg >> 2] = request.Value & 0xFFFF
