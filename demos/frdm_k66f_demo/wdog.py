if request.IsInit:
    wdog_unlocked = False
    wdog_seq = 0
elif request.IsRead:
    if request.Offset == 0x00:
        request.Value = 0x01D3
    elif request.Offset == 0x0E:
        request.Value = wdog_seq
    else:
        request.Value = 0
elif request.IsWrite:
    val = request.Value
    if request.Offset == 0x0E:
        if (val & 0xFFFF) == 0xC520:
            wdog_seq = 0xC520
        elif (val & 0xFFFF) == 0xD928 and wdog_seq == 0xC520:
            wdog_unlocked = True
            wdog_seq = 0
            self.Log(LogLevel.Info, "[WDOG] Watchdog successfully unlocked")
        else:
            wdog_seq = 0
    elif request.Offset == 0x00:
        if wdog_unlocked:
            self.Log(LogLevel.Info, "[WDOG] STCTRLH written: 0x%04X" % (val & 0xFFFF))
            wdog_unlocked = False
