#!/bin/sh
# SPDX-License-Identifier: MPL-2.0
# Warehouse Planet's build: fm1-base's tools/build.py on app/, after our small patches to fm1-base (patches/).
#   ./build.sh                    app/build/warehouse-planet.fwsc (the JieLi toolchain, the AC79 SDK)
#   ./build.sh --release 0.1      app/build/warehouse-planet-0.1.fwsc
#   ./build.sh --host | --web | --rfm1 [--release X.Y]
set -e
cd "$(dirname "$0")"
[ -f fm1-base/tools/build.py ] || git submodule update --init --recursive
for p in patches/*.patch; do
    [ -f "$p" ] || continue
    if git -C fm1-base apply --reverse --check "../$p" 2>/dev/null; then :            # already in
    else git -C fm1-base apply "../$p" && echo "build.sh: applied $p"; fi
done
exec "${PYTHON:-python3}" fm1-base/tools/build.py app "$@"
