#!/usr/bin/env bash
# ==============================================================================
# Isolated Sandbox Build Script for PulseView and Sigrok
# ==============================================================================
# Builds modified libsigrok, libsigrokdecode, and PulseView into a local
# sandbox prefix ($TOOLS_DIR/install) without touching or polluting the system
# libraries in /usr/local/ or the official source tree in ~/Applications/pulseview.
# ==============================================================================
set -e

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
INSTALL_PREFIX="$SCRIPT_DIR/install"
NPROC=$(nproc)

echo "===================================================================="
echo ">>> Building Sigrok Sandbox in: $SCRIPT_DIR"
echo ">>> Isolated Installation Prefix: $INSTALL_PREFIX"
echo "===================================================================="

mkdir -p "$INSTALL_PREFIX"
export PKG_CONFIG_PATH="$INSTALL_PREFIX/lib/pkgconfig:$INSTALL_PREFIX/share/pkgconfig:${PKG_CONFIG_PATH}"
export LD_LIBRARY_PATH="$INSTALL_PREFIX/lib:${LD_LIBRARY_PATH}"
export CFLAGS="-I$INSTALL_PREFIX/include ${CFLAGS}"
export CXXFLAGS="-I$INSTALL_PREFIX/include ${CXXFLAGS}"
export LDFLAGS="-L$INSTALL_PREFIX/lib ${LDFLAGS}"

# 1. Build libsigrok (hardware drivers & acquisition core)
echo ">>> [1/3] Building libsigrok..."
cd "$SCRIPT_DIR/libsigrok"
if [ ! -f "configure" ]; then
    ./autogen.sh
fi
./configure --prefix="$INSTALL_PREFIX" --disable-java --disable-python
make -j"$NPROC"
make install

# 2. Build libsigrokdecode (protocol decoder engine)
echo ">>> [2/3] Building libsigrokdecode..."
cd "$SCRIPT_DIR/libsigrokdecode"
if [ ! -f "configure" ]; then
    ./autogen.sh
fi
./configure --prefix="$INSTALL_PREFIX"
make -j"$NPROC"
make install

# 3. Build PulseView (Qt GUI frontend)
echo ">>> [3/4] Building PulseView..."
cd "$SCRIPT_DIR/pulseview"
cmake -B build -S . \
    -DCMAKE_BUILD_TYPE=Release \
    -DCMAKE_PREFIX_PATH="$INSTALL_PREFIX" \
    -DCMAKE_INSTALL_PREFIX="$INSTALL_PREFIX"
cmake --build build -j"$NPROC"
cmake --install build

# 4. Build sigrok-cli (Command line acquisition & decoder interface)
echo ">>> [4/4] Building sigrok-cli..."
cd "$SCRIPT_DIR/sigrok-cli"
if [ ! -f "configure" ]; then
    ./autogen.sh
fi
./configure --prefix="$INSTALL_PREFIX"
make -j"$NPROC"
make install

echo "===================================================================="
echo ">>> Sandbox Build Completed Successfully!"
echo ">>> Local PulseView Binary: $INSTALL_PREFIX/bin/pulseview"
echo ">>> Local sigrok-cli Binary: $INSTALL_PREFIX/bin/sigrok-cli"
echo "===================================================================="
