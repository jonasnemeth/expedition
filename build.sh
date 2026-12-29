#!/bin/sh
# Builds Expedition and, if asked, installs it for the user.
#   ./build.sh            build it, then start build/darwinism-expedition
#   ./build.sh install    also put it into ~/.local, with an entry in the app menu
#   ./build.sh uninstall  take it out again; bookmarks and history stay
set -eu
cd "$(dirname "$0")"
if [ "$(id -u)" = 0 ] && [ -n "${SUDO_USER:-}" ]; then
    echo "Please run this without sudo. It would install Expedition for root, not for you."
    exit 1
fi
apps="$HOME/.local/share/applications"

if [ "${1:-}" = uninstall ]; then
    rm -f "$HOME/.local/bin/darwinism-expedition" "$apps/darwinism-expedition.desktop"
    exit 0
fi

# Always from scratch: a newer version unpacked over an older one can carry file
# dates from before the last build, and make would then keep the old parts.
rm -rf build

if ! command -v cmake >/dev/null || ! cmake -S . -B build -Wno-dev -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX="$HOME/.local"; then
    echo
    echo "Something is missing. On Fedora, this installs what the build needs:"
    echo "  sudo dnf install gcc-c++ make cmake qt6-qtbase-devel qt6-qtbase-private-devel webkit2gtk4.1-devel qt6-qtsvg-devel wayland-devel"
    exit 1
fi
cmake --build build -j "$(nproc)"

if [ "${1:-}" = install ]; then
    cmake --install build
    echo "Installed. Start it from the app menu or with ~/.local/bin/darwinism-expedition"
else
    echo "Done. Start it with $PWD/build/darwinism-expedition"
fi
