# Renode Architecture Patches and Tree Overlays

This directory provides unified `.patch` diff files and **Tree Overlay** sources showing exact file placements within Renode and its `tlib` translation library.

## Directory Structure (Overlay)

```text
patches/renode/tree-overlay/
└── src/
    └── Infrastructure/
        └── src/
            └── Emulator/
                ├── Peripherals/
                │   └── Peripherals/
                │       └── GPIOPort/
                │           └── RX66N_Port.cs      # Renesas RX GPIO Port model (PDR/PODR/PIDR)
                └── Cores/
                    └── tlib/
                        └── arch/
                            └── rx/                # Native Renesas RX (RXv3) core in tlib
                                ├── arch_callbacks.c
                                ├── arch_callbacks.h
                                ├── arch_exports.c
                                ├── cpu_registers.c
                                ├── helper.c
                                ├── op_helper.c
                                └── translate.c
```

## Patch Files

- `0001-tlib-rx-and-tcg-fixes.patch`: Adds the native RX target architecture to `tlib`, implements instruction translation, and applies TCG register safety fixes for 64-bit hosts.
- `0002-renode-build-script.patch`: Updates `build.sh` to include `rx.le` in the default core build pipeline.

## How to Apply

From the root of `simulators/renode`:

```bash
git apply ../../patches/renode/0002-renode-build-script.patch
cd src/Infrastructure/src/Emulator/Cores/tlib
git apply ../../../../../../../patches/renode/0001-tlib-rx-and-tcg-fixes.patch
```
