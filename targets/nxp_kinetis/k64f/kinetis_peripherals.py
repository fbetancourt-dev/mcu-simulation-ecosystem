# Python peripheral model for NXP Kinetis FRDM-K64F GPIO, WDOG, and FTM0 in Renode
if request.IsInit:
    # State storage
    gpio_pddr = {"A": 0, "B": 0, "C": 0, "E": 0}
    gpio_pdor = {"A": 0, "B": 0, "C": 0, "E": 0}
    gpio_pdir = {"A": 0xFFFFFFFF, "B": 0xFFFFFFFF, "C": 0xFFFFFFFF, "E": 0xFFFFFFFF}
    wdog_unlocked = False
    wdog_seq = 0
    ftm_mod = 1000
    ftm_c0v = 500
    ftm_sc = 0

elif request.IsRead:
    offset = request.Offset
    # WDOG: 0x40052000
    if request.TargetAddress >= 0x40052000 and request.TargetAddress < 0x40053000:
        if offset == 0x00:
            request.Value = 0x01D3 # STCTRLH
        elif offset == 0x0E:
            request.Value = wdog_seq
        else:
            request.Value = 0

    # FTM0: 0x40038000
    elif request.TargetAddress >= 0x40038000 and request.TargetAddress < 0x40039000:
        if offset == 0x00:
            request.Value = ftm_sc
        elif offset == 0x08:
            request.Value = ftm_mod
        elif offset == 0x10:
            request.Value = ftm_c0v
        else:
            request.Value = 0

    # PORT PCRs: 0x40049000 - 0x4004E000
    elif request.TargetAddress >= 0x40049000 and request.TargetAddress < 0x4004E000:
        request.Value = 0x00000100 # Alt 1 GPIO

    # GPIO: 0x400FF000 - 0x400FF140
    elif request.TargetAddress >= 0x400FF000:
        port_idx = (request.TargetAddress - 0x400FF000) // 0x40
        port_name = ["A", "B", "C", "D", "E"][port_idx] if port_idx < 5 else "A"
        reg_off = offset % 0x40

        if reg_off == 0x00:   # PDOR
            request.Value = gpio_pdor.get(port_name, 0)
        elif reg_off == 0x10: # PDIR
            pdir = gpio_pdir.get(port_name, 0xFFFFFFFF)
            pddr = gpio_pddr.get(port_name, 0)
            pdor = gpio_pdor.get(port_name, 0)
            request.Value = (pdir & ~pddr) | (pdor & pddr)
        elif reg_off == 0x14: # PDDR
            request.Value = gpio_pddr.get(port_name, 0)
        else:
            request.Value = 0
    else:
        request.Value = 0

elif request.IsWrite:
    offset = request.Offset
    val = request.Value

    # WDOG: 0x40052000
    if request.TargetAddress >= 0x40052000 and request.TargetAddress < 0x40053000:
        if offset == 0x0E:
            if (val & 0xFFFF) == 0xC520:
                wdog_seq = 0xC520
            elif (val & 0xFFFF) == 0xD928 and wdog_seq == 0xC520:
                wdog_unlocked = True
                wdog_seq = 0
                self.Log(LogLevel.Info, "[WDOG] Watchdog successfully unlocked")
            else:
                wdog_seq = 0
        elif offset == 0x00:
            if wdog_unlocked:
                self.Log(LogLevel.Info, "[WDOG] STCTRLH written: 0x%04X" % (val & 0xFFFF))
                wdog_unlocked = False

    # FTM0: 0x40038000
    elif request.TargetAddress >= 0x40038000 and request.TargetAddress < 0x40039000:
        if offset == 0x00:
            ftm_sc = val
        elif offset == 0x08:
            ftm_mod = val
        elif offset == 0x10:
            ftm_c0v = val
            pct = (float(val) / float(ftm_mod) * 100.0) if ftm_mod > 0 else 0.0
            self.Log(LogLevel.Info, "[FTM0] Channel 0 PWM Duty Cycle -> %.1f%% (CV=%d, MOD=%d)" % (pct, val, ftm_mod))

    # PORT PCRs: 0x40049000 - 0x4004E000
    elif request.TargetAddress >= 0x40049000 and request.TargetAddress < 0x4004E000:
        pass # Accept pinmux writes

    # GPIO: 0x400FF000 - 0x400FF140
    elif request.TargetAddress >= 0x400FF000:
        port_idx = (request.TargetAddress - 0x400FF000) // 0x40
        port_name = ["A", "B", "C", "D", "E"][port_idx] if port_idx < 5 else "A"
        reg_off = offset % 0x40

        old_pdor = gpio_pdor.get(port_name, 0)

        if reg_off == 0x00:   # PDOR
            gpio_pdor[port_name] = val
        elif reg_off == 0x04: # PSOR
            gpio_pdor[port_name] |= val
        elif reg_off == 0x08: # PCOR
            gpio_pdor[port_name] &= ~val
        elif reg_off == 0x0C: # PTOR
            gpio_pdor[port_name] ^= val
        elif reg_off == 0x14: # PDDR
            gpio_pddr[port_name] = val

        new_pdor = gpio_pdor.get(port_name, 0)

        # Telemetry for FRDM-K64F RGB LEDs (Active Low)
        if port_name == "B":
            if (old_pdor ^ new_pdor) & (1 << 22):
                led_on = not bool(new_pdor & (1 << 22))
                self.Log(LogLevel.Info, "[PORTB] RED LED (PTB22) -> %s (level=%d)" % ("ON" if led_on else "OFF", 0 if led_on else 1))
            if (old_pdor ^ new_pdor) & (1 << 21):
                led_on = not bool(new_pdor & (1 << 21))
                self.Log(LogLevel.Info, "[PORTB] BLUE LED (PTB21) -> %s (level=%d)" % ("ON" if led_on else "OFF", 0 if led_on else 1))
        elif port_name == "E":
            if (old_pdor ^ new_pdor) & (1 << 26):
                led_on = not bool(new_pdor & (1 << 26))
                self.Log(LogLevel.Info, "[PORTE] GREEN LED (PTE26) -> %s (level=%d)" % ("ON" if led_on else "OFF", 0 if led_on else 1))
