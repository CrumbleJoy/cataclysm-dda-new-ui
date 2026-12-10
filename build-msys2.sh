#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")"
JOBS="${JOBS:-16}"
make version
make MSYS2=1 TILES=1 SOUND=1 RELEASE=1 LOCALIZE=1 LANGUAGES= \
  BACKTRACE=0 ASTYLE=0 LINTJSON=0 RUNTESTS=0 CCACHE=1 \
  WARNINGS='-Wall -Wextra -Wno-error' VERSION='0.I-1_7b2efa5' \
  LD='g++ -fuse-ld=lld' -j"$JOBS" cataclysm-tiles.exe
