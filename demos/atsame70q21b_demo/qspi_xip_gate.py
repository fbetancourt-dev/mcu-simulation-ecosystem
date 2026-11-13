#
# Renode Gated QSPI XIP Memory Controller
# Rejects AHB read accesses if the QSPI controller is disabled or not in Memory Mode.
# Emulates strict hardware gating matching QEMU and physical silicon truth.
#

if request.IsInit:
    xip_enabled = False
    xip_storage = {}
elif request.IsRead:
    offset = request.Offset
    if not xip_enabled:
        self.Log(LogLevel.Error, "[QSPI XIP GATE] Illegal AHB memory read at offset 0x%X while controller is disabled or not in XIP mode!" % offset)
        request.Value = 0x00000000
    else:
        # Return programmed storage word or default erased flash pattern (0xFFFFFFFF)
        request.Value = xip_storage.get(offset, 0xFFFFFFFF)
elif request.IsWrite:
    offset = request.Offset
    val = request.Value
    if offset == 0x0 and val == 0xA501:
        xip_enabled = True
        self.Log(LogLevel.Info, "[QSPI XIP GATE] Controller enabled in XIP Memory Mode.")
    elif offset == 0x0 and val == 0xA500:
        xip_enabled = False
        self.Log(LogLevel.Info, "[QSPI XIP GATE] Controller disabled.")
    elif xip_enabled:
        xip_storage[offset] = val
    else:
        self.Log(LogLevel.Warning, "[QSPI XIP GATE] Write ignored at offset 0x%X (controller disabled)" % offset)
