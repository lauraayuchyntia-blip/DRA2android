#!/usr/bin/env bash
set -euo pipefail

# Offline helper script to generate MIPS R5900 -> C++ code from your own SLUS_210.67
# using PS2Recomp and recomp/dra2_auto.toml, then batch it into CMake unity shards.
#
# Usage:
#   ./recomp/build_recomp.sh /path/to/SLUS_210.67 [recomp_out_dir] [unity_out_dir]
#
# Env overrides:
#   PS2_ANALYZER=/path/to/ps2_analyzer
#   PS2_RECOMP=/path/to/ps2_recomp
#   BATCH_SIZE=128

ELF_PATH="${1:-SLUS_210.67}"
OUT_DIR="${2:-recomp/generated}"
UNITY_DIR="${3:-recomp/unity}"
BATCH_SIZE="${BATCH_SIZE:-128}"
PS2_ANALYZER="${PS2_ANALYZER:-ps2_analyzer}"
PS2_RECOMP="${PS2_RECOMP:-ps2_recomp}"

if [[ ! -f "$ELF_PATH" ]]; then
  echo "Error: ELF not found: $ELF_PATH" >&2
  exit 1
fi

EXPECTED_SHA="590f453c7e39faeec8a2e46352b2655a18d1eb6e12fe693fe75583efcd15dacd"
ACTUAL_SHA="$(sha256sum "$ELF_PATH" | awk '{print $1}')"
if [[ "$ACTUAL_SHA" != "$EXPECTED_SHA" ]]; then
  echo "Warning: SHA-256 mismatch!" >&2
  echo "  expected: $EXPECTED_SHA" >&2
  echo "  actual:   $ACTUAL_SHA" >&2
fi

mkdir -p "$OUT_DIR"

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
TOML_CFG="$SCRIPT_DIR/dra2_auto.toml"
RUN_TOML="$OUT_DIR/dra2_run.toml"

if command -v "$PS2_RECOMP" >/dev/null 2>&1; then
  if [[ -f "$TOML_CFG" ]]; then
    cp "$TOML_CFG" "$RUN_TOML"
    sed -i "s|^input = .*|input = \"$(realpath "$ELF_PATH")\"|" "$RUN_TOML"
    sed -i "s|^output = .*|output = \"$(realpath "$OUT_DIR")/\"|" "$RUN_TOML"
  elif command -v "$PS2_ANALYZER" >/dev/null 2>&1; then
    "$PS2_ANALYZER" "$ELF_PATH" "$RUN_TOML"
  else
    echo "Error: Neither $TOML_CFG nor $PS2_ANALYZER found." >&2
    exit 1
  fi

  echo "Running $PS2_RECOMP $RUN_TOML ..."
  "$PS2_RECOMP" "$RUN_TOML"
  python3 "$SCRIPT_DIR/generate_unity_build.py" "$OUT_DIR" "$UNITY_DIR" --batch-size "$BATCH_SIZE"
else
  echo "Note: '$PS2_RECOMP' is not installed in PATH."
  echo "Build PS2Recomp (https://github.com/ran-j/PS2Recomp) first, then re-run:"
  echo "  PS2_RECOMP=/path/to/ps2_recomp $0 \"$ELF_PATH\" \"$OUT_DIR\" \"$UNITY_DIR\""
fi
