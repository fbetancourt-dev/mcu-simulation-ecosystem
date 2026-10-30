if request.IsInit:
    pdor = [0, 0, 0, 0, 0] # A, B, C, D, E
    pddr = [0, 0, 0, 0, 0]
    pdir = [0xFFFFFFFF, 0xFFFFFFFF, 0xFFFFFFFF, 0xFFFFFFFF, 0xFFFFFFFF]
elif request.IsRead:
    port_idx = (request.Offset // 0x40) % 5
    reg_off = request.Offset % 0x40
    if reg_off == 0x00: # PDOR
        request.Value = pdor[port_idx]
    elif reg_off == 0x10: # PDIR
        request.Value = (pdir[port_idx] & ~pddr[port_idx]) | (pdor[port_idx] & pddr[port_idx])
    elif reg_off == 0x14: # PDDR
        request.Value = pddr[port_idx]
    else:
        request.Value = 0
elif request.IsWrite:
    port_idx = (request.Offset // 0x40) % 5
    reg_off = request.Offset % 0x40
    val = request.Value
    old_pdor = pdor[port_idx]
    if reg_off == 0x00:   # PDOR
        pdor[port_idx] = val
    elif reg_off == 0x04: # PSOR
        pdor[port_idx] |= val
    elif reg_off == 0x08: # PCOR
        pdor[port_idx] &= ~val
    elif reg_off == 0x0C: # PTOR
        pdor[port_idx] ^= val
    elif reg_off == 0x14: # PDDR
        pddr[port_idx] = val

    # Telemetry for FRDM-K66F RGB LEDs
    # Red: PTC9 (port 2, bit 9)
    if port_idx == 2 and ((old_pdor ^ pdor[port_idx]) & (1 << 9)):
        led_on = not bool(pdor[port_idx] & (1 << 9))
        self.Log(LogLevel.Info, "[PORTC] RED LED (PTC9) -> %s (level=%d)" % ("ON" if led_on else "OFF", 0 if led_on else 1))
    # Green: PTE6 (port 4, bit 6)
    if port_idx == 4 and ((old_pdor ^ pdor[port_idx]) & (1 << 6)):
        led_on = not bool(pdor[port_idx] & (1 << 6))
        self.Log(LogLevel.Info, "[PORTE] GREEN LED (PTE6) -> %s (level=%d)" % ("ON" if led_on else "OFF", 0 if led_on else 1))
    # Blue: PTA11 (port 0, bit 11)
    if port_idx == 0 and ((old_pdor ^ pdor[port_idx]) & (1 << 11)):
        led_on = not bool(pdor[port_idx] & (1 << 11))
        self.Log(LogLevel.Info, "[PORTA] BLUE LED (PTA11) -> %s (level=%d)" % ("ON" if led_on else "OFF", 0 if led_on else 1))
