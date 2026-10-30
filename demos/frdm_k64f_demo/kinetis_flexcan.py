# Kinetis FlexCAN (FlexCAN0) PythonPeripheral for Renode v1.17.0
# Features: 16 MBs, internal loopback (CTRL1_LPB), IFLAG1 interrupt delivery

if request.IsInit:
    can_mcr = 0xD890000F
    can_ctrl1 = 0
    can_timer = 0
    can_imask1 = 0
    can_iflag1 = 0
    mb_cs = [0] * 16
    mb_id = [0] * 16
    mb_d0 = [0] * 16
    mb_d1 = [0] * 16
elif request.IsRead:
    if request.Offset >= 0x80 and request.Offset < 0x180:
        mb_idx = int((request.Offset - 0x80) // 0x10)
        word = int(((request.Offset - 0x80) % 0x10) // 4)
        if word == 0:
            request.Value = mb_cs[mb_idx]
        elif word == 1:
            request.Value = mb_id[mb_idx]
        elif word == 2:
            request.Value = mb_d0[mb_idx]
        elif word == 3:
            request.Value = mb_d1[mb_idx]
    elif request.Offset == 0x00:
        request.Value = can_mcr
    elif request.Offset == 0x04:
        request.Value = can_ctrl1
    elif request.Offset == 0x08:
        can_timer += 1
        request.Value = can_timer
    elif request.Offset == 0x28:
        request.Value = can_imask1
    elif request.Offset == 0x30:
        request.Value = can_iflag1
    else:
        request.Value = 0
elif request.IsWrite:
    val = request.Value
    if request.Offset >= 0x80 and request.Offset < 0x180:
        mb_idx = int((request.Offset - 0x80) // 0x10)
        word = int(((request.Offset - 0x80) % 0x10) // 4)
        if word == 0:
            mb_cs[mb_idx] = val
            code = (val >> 24) & 0x0F
            dlc = (val >> 16) & 0x0F
            if code == 0x0C: # TX request
                tx_id = (mb_id[mb_idx] >> 18) & 0x7FF
                self.Log(LogLevel.Info, '[Renode FlexCAN0] TX Frame MB%d: ID=0x%03X DLC=%d Payload=0x%08X %08X' % (mb_idx, tx_id, dlc, mb_d0[mb_idx], mb_d1[mb_idx]))
                can_iflag1 |= (1 << mb_idx) # TX flag
                mb_cs[mb_idx] = (mb_cs[mb_idx] & ~(0x0F << 24)) | (0x08 << 24) # Inactive
                if can_ctrl1 & (1 << 12): # LPB loopback
                    mb_id[1] = mb_id[mb_idx]
                    mb_d0[1] = mb_d0[mb_idx]
                    mb_d1[1] = mb_d1[mb_idx]
                    mb_cs[1] = (0x02 << 24) | (dlc << 16) # FULL
                    can_iflag1 |= (1 << 1) # MB1 RX flag
                    self.Log(LogLevel.Info, '[Renode FlexCAN0] RX Loopback MB1: ID=0x%03X DLC=%d (IFLAG1=0x%02X)' % (tx_id, dlc, can_iflag1))
        elif word == 1:
            mb_id[mb_idx] = val
        elif word == 2:
            mb_d0[mb_idx] = val
        elif word == 3:
            mb_d1[mb_idx] = val
    elif request.Offset == 0x00:
        can_mcr = val
    elif request.Offset == 0x04:
        can_ctrl1 = val
    elif request.Offset == 0x28:
        can_imask1 = val
    elif request.Offset == 0x30:
        can_iflag1 &= ~val # W1C
