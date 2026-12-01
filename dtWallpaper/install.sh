#!/usr/bin/env bash
set -euo pipefail
SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
mkdir -p "$HOME/.local/bin" "$HOME/.dt/icons" "$HOME/.dt/types/fp_dynamic"
install -m 755 "$SCRIPT_DIR/cde-bing-wallpaper" "$HOME/.local/bin/cde-bing-wallpaper"
ln -sf "$HOME/.local/bin/cde-bing-wallpaper" "$HOME/.local/bin/dtWallpaper"
ln -sf "$HOME/.local/bin/cde-bing-wallpaper" "$HOME/.local/bin/dtwallpaper"
cp -f "$SCRIPT_DIR"/icons/*.pm "$HOME/.dt/icons/"
cp -f "$SCRIPT_DIR/cde/dtwallpaper1.fp" "$HOME/.dt/types/fp_dynamic/dtwallpaper1.fp"
sed "s|__HOME__|$HOME|g" "$SCRIPT_DIR/cde/dtwallpaper.dt.in" > "$HOME/.dt/types/dtwallpaper.dt"
if [ -x /usr/dt/bin/dtaction ]; then /usr/dt/bin/dtaction ReloadActions 2>/dev/null || true; fi
echo "Installed dtWallpaper -> $HOME/.local/bin/cde-bing-wallpaper"
