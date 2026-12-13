#!/usr/bin/env bash
cd "$(dirname "$0")"
# Hyprland on this machine otherwise binds the window to the AMD APU.
export __GLX_VENDOR_LIBRARY_NAME=nvidia
exec ./build/engine "$@"
