# STR710 GTD 1.5 Display, Keypad & USB Host Demo

Interactive Renode demo for the STMicroelectronics **STR710** (ARM7TDMI) featuring:
- **UC1608 240x128 Monochrome LCD** (`UC1608_Parallel.cs` over `IOPORT0`, streamed to `gtd_panel.py` via TCP `:12390`).
- **3x4 Matrix Keypad** (`GTD_KeypadMatrix.cs` on `IOPORT1`, clickable buttons in `gtd_panel.py`).
- **MAX3421E USB Host Controller** (`MAX3421E_USBHost.cs` on `BSPI0` + `XTI@0`, mounting `usb_drive/` as a 33 MB FAT32 image `usb.img` via `tools/folder_to_usb.py`).

## Quick Start

1. Build the bare-metal firmware (requires `arm-none-eabi-gcc`):
   ```bash
   make -C firmware
   ```
2. Launch the visual panel and Renode simulation:
   - **Linux**: `./run_gtd.sh`
   - **Windows**: `run_gtd.bat`
