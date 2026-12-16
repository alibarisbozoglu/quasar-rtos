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
"$ZEPHYR_WS/venv/bin/pip" install -q -r "$ZEPHYR_WS/zephyr/scripts/requirements-base.txt"
echo "Zephyr $(git -C "$ZEPHYR_WS/zephyr" describe --tags) in $ZEPHYR_WS"
