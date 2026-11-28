# STMicroelectronics STR71x APB Bridge Control PythonPeripheral for Renode v1.17.0
# Bases: 0xC0000000 (APB1), 0xE0000000 (APB2)

if request.IsInit:
    ckdis = 0x00000000
    swres = 0x00000000
elif request.IsRead:
    if request.Offset == 0x10:
        request.Value = ckdis
    elif request.Offset == 0x14:
        request.Value = swres
    else:
        request.Value = 0
elif request.IsWrite:
    if request.Offset == 0x10:
        ckdis = request.Value & 0xFFFFFFFF
    elif request.Offset == 0x14:
        swres = request.Value & 0xFFFFFFFF
