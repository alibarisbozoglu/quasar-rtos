#!/bin/sh
# Get Zephyr into $ZEPHYR_WS (about 800 MB; set ZEPHYR_WS in local.env to put it on another disk): a shallow
# clone of the release below and a Python venv with its build requirements. No west, no modules, no Zephyr SDK:
# the app uses Zephyr's own kernel and minimal libc, and this repository's RV32 GCC.
set -e
. "$(dirname "$0")/env.sh"
V=v4.5.0
mkdir -p "$ZEPHYR_WS"
[ -d "$ZEPHYR_WS/zephyr" ] ||
  git clone -q --depth 1 -b $V https://github.com/zephyrproject-rtos/zephyr.git "$ZEPHYR_WS/zephyr"
[ -x "$ZEPHYR_WS/venv/bin/python3" ] || python3 -m venv "$ZEPHYR_WS/venv"
# one small patch, without effect unless CONFIG_PMP_RESERVED_SLOTS is set (the update agent together with Zephyr)
for p in "$ROOT"/zephyr/patches/*.patch; do
  git -C "$ZEPHYR_WS/zephyr" apply --check -R "$p" 2> /dev/null || git -C "$ZEPHYR_WS/zephyr" apply "$p"
done
"$ZEPHYR_WS/venv/bin/pip" install -q -r "$ZEPHYR_WS/zephyr/scripts/requirements-base.txt"
# gperf, only needed for user mode
if ! command -v gperf > /dev/null && [ ! -x "$ZEPHYR_WS/tools/usr/bin/gperf" ]; then
  mkdir -p "$ZEPHYR_WS/tools/src" && cd "$ZEPHYR_WS/tools"
  curl -sSfL -o gperf-3.1.tar.gz https://ftpmirror.gnu.org/gperf/gperf-3.1.tar.gz
  echo "588546b945bba4b70b6a3a616e80b4ab466e3f33024a352fc2198112cdbb3ae2  gperf-3.1.tar.gz" | sha256sum -c --quiet
  tar -xzf gperf-3.1.tar.gz -C src
  (cd src/gperf-3.1 && ./configure -q --prefix="$ZEPHYR_WS/tools/usr" CXXFLAGS="-O2 -std=gnu++14" && make -s install)
fi
echo "Zephyr $(git -C "$ZEPHYR_WS/zephyr" describe --tags) in $ZEPHYR_WS"
