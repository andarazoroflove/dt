#!/usr/bin/env bash
set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
mkdir -p "$HOME/.local/bin" "$HOME/.dt/icons" "$HOME/.dt/types/fp_dynamic" "$HOME/Documents/dtPad"

install -m 755 "$SCRIPT_DIR/dtpad_app.py" "$HOME/.local/bin/dtpad"
ln -sf "$HOME/.local/bin/dtpad" "$HOME/.local/bin/dtPad"
cp -f "$SCRIPT_DIR"/icons/*.pm "$HOME/.dt/icons/"
cp -f "$SCRIPT_DIR/cde/dtpad1.fp" "$HOME/.dt/types/fp_dynamic/dtpad1.fp"
sed "s|__HOME__|$HOME|g" "$SCRIPT_DIR/cde/dtpad_legal.dt.in" > "$HOME/.dt/types/dtpad_legal.dt"

if [ -x /usr/dt/bin/dtaction ]; then
    /usr/dt/bin/dtaction ReloadActions 2>/dev/null || true
fi
echo "Installed dtPad -> $HOME/.local/bin/dtPad"
