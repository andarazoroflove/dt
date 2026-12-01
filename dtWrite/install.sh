#!/usr/bin/env bash
set -euo pipefail
SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"

mkdir -p "$HOME/.local/bin" "$HOME/.dt/icons" "$HOME/.dt/types/fp_dynamic"

install -m 755 "$SCRIPT_DIR/dtwrite" "$HOME/.local/bin/dtwrite"
ln -sf "$HOME/.local/bin/dtwrite" "$HOME/.local/bin/dtWrite"
cp -f "$SCRIPT_DIR"/icons/*.pm "$HOME/.dt/icons/"
cp -f "$SCRIPT_DIR/cde/dtwrite1.fp" "$HOME/.dt/types/fp_dynamic/dtwrite1.fp"
sed "s|__HOME__|$HOME|g" "$SCRIPT_DIR/cde/dtwrite.dt.in" > "$HOME/.dt/types/dtwrite.dt"

if [ -x /usr/dt/bin/dtaction ]; then
    /usr/dt/bin/dtaction ReloadActions 2>/dev/null || true
fi
echo "Installed dtWrite -> $HOME/.local/bin/dtwrite"
