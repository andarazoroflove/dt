#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "${BASH_SOURCE[0]}")"
make
make install
echo "Installed dtVPN -> $HOME/.local/bin/cde-vpn-manager"
