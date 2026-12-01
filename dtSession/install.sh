#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "${BASH_SOURCE[0]}")"
make
make install
echo "Installed dtSession companions into $HOME/.local/bin and $HOME/.local/lib"
