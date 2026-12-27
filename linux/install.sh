#!/bin/sh
# Installs jbl-cli from GitHub (if missing), then builds and installs jbl-gui.
set -e
gui_dir=$(cd "$(dirname "$0")" && pwd)

if [ "$(id -u)" -eq 0 ]; then
    echo "Run this as your normal user, not with sudo." >&2
    exit 1
fi

if ! pacman -Q jbl-cli >/dev/null 2>&1; then
    command -v git >/dev/null || sudo pacman -S --needed git
    tmp=$(mktemp -d)
    trap 'rm -rf "$tmp"' EXIT
    git clone --depth 1 https://github.com/abdul-rafay-mirza/jbl-cli.git "$tmp"
    (cd "$tmp" && makepkg -si)
fi

cd "$gui_dir"
makepkg -si
