#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")"
source ./env.sh
NODE_PATH=${NODE_PATH:-"$SDK/node_modules"} node tests/ui.cjs
