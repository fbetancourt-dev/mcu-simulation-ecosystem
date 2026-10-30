if request.IsInit:
    pass
elif request.IsRead:
    request.Value = 0x00000100 # Alt 1 GPIO
elif request.IsWrite:
    pass
