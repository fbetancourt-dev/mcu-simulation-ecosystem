#!/usr/bin/env bash
# ==============================================================================
# MCU Simulation Ecosystem - Automated Simulator Builder & Installer
# Target: Linux / Ubuntu (Native) & Windows Cross-Compilation
# ==============================================================================
set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
REPO_ROOT="$(cd "$SCRIPT_DIR/.." && pwd)"

QEMU_SRC="$REPO_ROOT/simulators/qemu"
RENODE_SRC="$REPO_ROOT/simulators/renode"

# Defaults
BUILD_QEMU=0
BUILD_RENODE=0
CLEAN_BUILD=0
INSTALL_BINARIES=0
CROSS_WINDOWS=0
NUM_JOBS="$(nproc 2>/dev/null || echo 4)"
INSTALL_PREFIX="$HOME/Applications"
QEMU_TARGETS="arm-softmmu,rx-softmmu,riscv32-softmmu,riscv64-softmmu,aarch64-softmmu"

# Terminal Colors
BOLD="\033[1m"
GREEN="\033[0;32m"
BLUE="\033[0;34m"
YELLOW="\033[1;33m"
RED="\033[0;31m"
NC="\033[0m"

usage() {
    cat << 'USG'
Usage: build_simulators.sh [OPTIONS]

Simulator Selection:
  --all               Build both QEMU 11.1.3 and Renode v1.17.0 (default)
  --qemu              Build only QEMU 11.1.3
  --renode            Build only Renode v1.17.0

Action Modes:
  --build-only        Only compile simulators out-of-source (default)
  --install           Install compiled binaries to target directory and update PATH symlinks
  --clean             Clean build artifacts before building
  --cross-windows     Cross-compile QEMU for Windows x86_64 using MinGW (.exe)

Build Configuration:
  -j, --jobs N        Number of parallel build threads
  --prefix DIR        Installation destination directory
  --targets LIST      Comma-separated list of QEMU targets
  -h, --help          Display this help message and exit

Examples:
  ./scripts/build_simulators.sh                          # Compile both simulators (out-of-source)
  ./scripts/build_simulators.sh --qemu                   # Compile only QEMU
  ./scripts/build_simulators.sh --install                # Compile both and install to ~/Applications/
  ./scripts/build_simulators.sh --qemu --install         # Compile QEMU and install to ~/Applications/qemu/
  ./scripts/build_simulators.sh --qemu --cross-windows   # Cross-compile Windows .exe binaries from Linux
USG
    exit 0
}

# Parse Command-Line Arguments
if [ $# -eq 0 ]; then
    BUILD_QEMU=1
    BUILD_RENODE=1
fi

while [ $# -gt 0 ]; do
    case "$1" in
        --all)
            BUILD_QEMU=1
            BUILD_RENODE=1
            shift
            ;;
        --qemu)
            BUILD_QEMU=1
            shift
            ;;
        --renode)
            BUILD_RENODE=1
            shift
            ;;
        --build-only)
            INSTALL_BINARIES=0
            shift
            ;;
        --install)
            INSTALL_BINARIES=1
            shift
            ;;
        --clean)
            CLEAN_BUILD=1
            shift
            ;;
        --cross-windows)
            CROSS_WINDOWS=1
            BUILD_QEMU=1
            shift
            ;;
        -j|--jobs)
            NUM_JOBS="$2"
            shift 2
            ;;
        --prefix)
            INSTALL_PREFIX="$2"
            shift 2
            ;;
        --targets)
            QEMU_TARGETS="$2"
            shift 2
            ;;
        -h|--help)
            usage
            ;;
        *)
            echo -e "${RED}[ERROR] Unknown option: $1${NC}"
            usage
            ;;
    esac
done

if [ "$BUILD_QEMU" -eq 0 ] && [ "$BUILD_RENODE" -eq 0 ]; then
    BUILD_QEMU=1
    BUILD_RENODE=1
fi

echo -e "${BOLD}${BLUE}======================================================================${NC}"
echo -e "${BOLD}${BLUE}      MCU SIMULATION ECOSYSTEM - BUILD & INSTALLATION ENGINE          ${NC}"
echo -e "${BOLD}${BLUE}======================================================================${NC}"
echo -e "  * QEMU Target:     $([ "$BUILD_QEMU" -eq 1 ] && echo -e "${GREEN}ENABLED${NC}" || echo "DISABLED")"
echo -e "  * Renode Target:   $([ "$BUILD_RENODE" -eq 1 ] && echo -e "${GREEN}ENABLED${NC}" || echo "DISABLED")"
echo -e "  * Clean Build:     $([ "$CLEAN_BUILD" -eq 1 ] && echo -e "${YELLOW}YES${NC}" || echo "NO")"
echo -e "  * Installation:    $([ "$INSTALL_BINARIES" -eq 1 ] && echo -e "${GREEN}YES (${INSTALL_PREFIX})${NC}" || echo "BUILD ONLY")"
echo -e "  * Parallel Jobs:   ${BOLD}${NUM_JOBS}${NC}"
if [ "$CROSS_WINDOWS" -eq 1 ]; then
    echo -e "  * Windows Cross:   ${YELLOW}ENABLED (MinGW x86_64)${NC}"
fi
echo -e "${BLUE}----------------------------------------------------------------------${NC}"

# 1. BUILD QEMU 11.1.3
if [ "$BUILD_QEMU" -eq 1 ]; then
    echo ""
    echo -e "${BOLD}>>> [1/2] Building QEMU 11.1.3 (RX66N, K64F/K66F, ATSAME70, SAMD, STR710)...${NC}"
    
    if [ "$CROSS_WINDOWS" -eq 1 ]; then
        QEMU_BUILD_DIR="$QEMU_SRC/build-win64"
    else
        QEMU_BUILD_DIR="$QEMU_SRC/build"
    fi

    if [ "$CLEAN_BUILD" -eq 1 ] && [ -d "$QEMU_BUILD_DIR" ]; then
        echo -e "${YELLOW}[*] Cleaning QEMU build directory: $QEMU_BUILD_DIR${NC}"
        rm -rf "$QEMU_BUILD_DIR"
    fi

    mkdir -p "$QEMU_BUILD_DIR"
    cd "$QEMU_BUILD_DIR"

    if [ ! -f "build.ninja" ]; then
        echo -e "[*] Configuring QEMU build with Meson & Ninja..."
        if [ "$CROSS_WINDOWS" -eq 1 ]; then
            which x86_64-w64-mingw32-gcc >/dev/null 2>&1 || {
                echo -e "${RED}[ERROR] x86_64-w64-mingw32-gcc not found. Install with: sudo apt install gcc-mingw-w64-x86-64 ninja-build${NC}"
                exit 1
            }
            ../configure \
                --cross-prefix=x86_64-w64-mingw32- \
                --target-list="$QEMU_TARGETS" \
                --enable-debug \
                --disable-docs
        else
            ../configure \
                --prefix="$INSTALL_PREFIX/qemu" \
                --target-list="$QEMU_TARGETS" \
                --enable-debug \
                --disable-docs
        fi
    fi

    echo -e "[*] Compiling QEMU with $NUM_JOBS jobs..."
    ninja -j"$NUM_JOBS"

    echo -e "${GREEN}✅ QEMU compilation successful!${NC}"

    if [ "$INSTALL_BINARIES" -eq 1 ] && [ "$CROSS_WINDOWS" -eq 0 ]; then
        echo -e "[*] Installing QEMU to $INSTALL_PREFIX/qemu..."
        mkdir -p "$INSTALL_PREFIX/qemu/bin"
        cp -f "$QEMU_BUILD_DIR/qemu-system-arm" "$INSTALL_PREFIX/qemu/bin/"
        cp -f "$QEMU_BUILD_DIR/qemu-system-rx" "$INSTALL_PREFIX/qemu/bin/"
        
        mkdir -p "$HOME/.local/bin"
        ln -sf "$INSTALL_PREFIX/qemu/bin/qemu-system-arm" "$HOME/.local/bin/qemu-system-arm"
        ln -sf "$INSTALL_PREFIX/qemu/bin/qemu-system-rx" "$HOME/.local/bin/qemu-system-rx"
        echo -e "${GREEN}✅ Symlinks updated in ~/.local/bin/ (qemu-system-arm, qemu-system-rx)${NC}"
    elif [ "$CROSS_WINDOWS" -eq 1 ]; then
        echo -e "${GREEN}✅ Windows executables ready in:${NC} $QEMU_BUILD_DIR/"
        ls -lh "$QEMU_BUILD_DIR"/qemu-system-*.exe 2>/dev/null || true
    fi
fi

# 2. BUILD RENODE v1.17.0
if [ "$BUILD_RENODE" -eq 1 ]; then
    echo ""
    echo -e "${BOLD}>>> [2/2] Building Renode v1.17.0 (RXv3 TLIB, Fast IRQ FINTV, WFI Fix)...${NC}"
    cd "$RENODE_SRC"

    if [ "$CLEAN_BUILD" -eq 1 ]; then
        echo -e "${YELLOW}[*] Cleaning Renode build output...${NC}"
        rm -rf output/ bin/
    fi

    echo -e "[*] Running Renode compilation pipeline (./build.sh --skip-fetch)..."
    ./build.sh --skip-fetch

    echo -e "${GREEN}✅ Renode compilation successful!${NC}"

    if [ "$INSTALL_BINARIES" -eq 1 ]; then
        echo -e "[*] Installing Renode to $INSTALL_PREFIX/renode..."
        mkdir -p "$INSTALL_PREFIX/renode"
        
        if [ -d "$RENODE_SRC/output/bin/Release" ]; then
            cp -ru "$RENODE_SRC/output/bin/Release/"* "$INSTALL_PREFIX/renode/"
        fi
        
        mkdir -p "$HOME/.local/bin"
        if [ -f "$INSTALL_PREFIX/renode/Renode.dll" ]; then
            rm -f "$INSTALL_PREFIX/renode/renode"
            printf '#!/usr/bin/env bash\nexec dotnet "$(dirname "$(readlink -f "$0")")/Renode.dll" "$@"\n' > "$INSTALL_PREFIX/renode/renode"
            chmod +x "$INSTALL_PREFIX/renode/renode"
            ln -sf "$INSTALL_PREFIX/renode/renode" "$HOME/.local/bin/renode"
        fi
        echo -e "${GREEN}✅ Renode installed in $INSTALL_PREFIX/renode and linked to ~/.local/bin/renode${NC}"
    fi
fi

echo ""
echo -e "${BOLD}${GREEN}======================================================================${NC}"
echo -e "${BOLD}${GREEN}🎉 SIMULATOR BUILD & INSTALLATION COMPLETED SUCCESSFULLY!             ${NC}"
echo -e "${BOLD}${GREEN}======================================================================${NC}"
