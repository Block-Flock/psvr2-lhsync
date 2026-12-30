#!/bin/sh
# Copyright 2026, Block-Flock and contributors
# SPDX-License-Identifier: BSL-1.0
# Copies the sync from a checkout of psvr2-ohls, where it is developed. Usage: tools/update-from-ohls.sh <checkout>
set -eu
from=${1:?usage: $0 <checkout of psvr2-ohls>}
cd "$(dirname "$0")/.."
rm -rf src/psvr2 include third_party/questlhsync third_party/Catch2
mkdir -p src/psvr2 include/xrt include/util third_party
cp "$from"/src/xrt/drivers/psvr2/psvr2_lighthouse_* src/psvr2/
for f in xrt_defines xrt_compiler xrt_results xrt_config_os; do cp "$from/src/xrt/include/xrt/$f.h" include/xrt/; done
for f in u_logging u_pretty_print; do cp "$from/src/xrt/auxiliary/util/$f.h" include/util/; done
cp -r "$from"/src/external/questlhsync "$from"/src/external/Catch2 third_party/
cp "$from"/tests/tests_psvr2_lighthouse_sync.cpp tests/
cp "$from"/LICENSE LICENSE
