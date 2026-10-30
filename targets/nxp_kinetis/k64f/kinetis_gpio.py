if request.IsInit:
    pdor = 0
    pddr = 0
    pdir = 0xFFFFFFFF
elif request.IsRead:
    reg_off = request.Offset
    if reg_off == 0x00: # PDOR
        request.Value = pdor
    elif reg_off == 0x10: # PDIR
        request.Value = (pdir & ~pddr) | (pdor & pddr)
    elif reg_off == 0x14: # PDDR
        request.Value = pddr
    else:
        request.Value = 0
elif request.IsWrite:
    reg_off = request.Offset
    val = request.Value
    old_pdor = pdor
    if reg_off == 0x00:   # PDOR
        pdor = val
    elif reg_off == 0x04: # PSOR
        pdor |= val
    elif reg_off == 0x08: # PCOR
        pdor &= ~val
    elif reg_off == 0x0C: # PTOR
        pdor ^= val
    elif reg_off == 0x14: # PDDR
        pddr = val

    # Telemetry for Red/Blue/Green LEDs
    if (old_pdor ^ pdor) & (1 << 22):
        led_on = not bool(pdor & (1 << 22))
        self.Log(LogLevel.Info, "[PORTB] RED LED (PTB22) -> %s (level=%d)" % ("ON" if led_on else "OFF", 0 if led_on else 1))
    if (old_pdor ^ pdor) & (1 << 21):
        led_on = not bool(pdor & (1 << 21))
        self.Log(LogLevel.Info, "[PORTB] BLUE LED (PTB21) -> %s (level=%d)" % ("ON" if led_on else "OFF", 0 if led_on else 1))
    if (old_pdor ^ pdor) & (1 << 26):
        led_on = not bool(pdor & (1 << 26))
        self.Log(LogLevel.Info, "[PORTE] GREEN LED (PTE26) -> %s (level=%d)" % ("ON" if led_on else "OFF", 0 if led_on else 1))
