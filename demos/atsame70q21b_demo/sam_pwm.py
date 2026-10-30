# Python peripheral model for SAM PWM0
if request.IsInit:
    channels = {}
    clk = 0
    sr = 0
elif request.IsRead:
    offset = request.Offset
    if offset == 0x00:
        request.Value = clk
    elif offset == 0x0C:
        request.Value = sr
    elif offset >= 0x200:
        ch = (offset - 0x200) // 0x20
        ch_off = (offset - 0x200) % 0x20
        c = channels.get(ch, {"cprd": 1000, "cdty": 0})
        if ch_off == 0x04:
            request.Value = c["cdty"]
        elif ch_off == 0x0C:
            request.Value = c["cprd"]
        else:
            request.Value = 0
    else:
        request.Value = 0
elif request.IsWrite:
    offset = request.Offset
    val = request.Value
    if offset == 0x00:
        clk = val
    elif offset == 0x04: # ENA
        sr |= val
        for i in range(4):
            if val & (1 << i):
                c = channels.get(i, {"cprd": 1000, "cdty": 0})
                pct = (float(c["cdty"]) / float(c["cprd"]) * 100.0) if c["cprd"] > 0 else 0.0
                self.Log(LogLevel.Info, "[PWM0] Channel %d Enabled -> Period=%d, Duty=%d (%.1f%%)" % (i, c["cprd"], c["cdty"], pct))
    elif offset == 0x08: # DIS
        sr &= ~val
    elif offset >= 0x200:
        ch = (offset - 0x200) // 0x20
        ch_off = (offset - 0x200) % 0x20
        if ch not in channels:
            channels[ch] = {"cprd": 1000, "cdty": 0}
        if ch_off == 0x04: # CDTY
            channels[ch]["cdty"] = val
            pct = (float(val) / float(channels[ch]["cprd"]) * 100.0) if channels[ch]["cprd"] > 0 else 0.0
            self.Log(LogLevel.Info, "[PWM0] Channel %d Duty Updated: %d (%.1f%%)" % (ch, val, pct))
        elif ch_off == 0x0C: # CPRD
            channels[ch]["cprd"] = val
            pct = (float(channels[ch]["cdty"]) / float(val) * 100.0) if val > 0 else 0.0
            self.Log(LogLevel.Info, "[PWM0] Channel %d Period Updated: %d" % (ch, val))
