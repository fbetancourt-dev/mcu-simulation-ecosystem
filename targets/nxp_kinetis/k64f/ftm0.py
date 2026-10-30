if request.IsInit:
    ftm_mod = 1000
    ftm_c0v = 500
    ftm_sc = 0
elif request.IsRead:
    if request.Offset == 0x00:
        request.Value = ftm_sc
    elif request.Offset == 0x08:
        request.Value = ftm_mod
    elif request.Offset == 0x10:
        request.Value = ftm_c0v
    else:
        request.Value = 0
elif request.IsWrite:
    val = request.Value
    if request.Offset == 0x00:
        ftm_sc = val
    elif request.Offset == 0x08:
        ftm_mod = val
    elif request.Offset == 0x10:
        ftm_c0v = val
        pct = (float(val) / float(ftm_mod) * 100.0) if ftm_mod > 0 else 0.0
        self.Log(LogLevel.Info, "[FTM0] Channel 0 PWM Duty Cycle -> %.1f%% (CV=%d, MOD=%d)" % (pct, val, ftm_mod))
