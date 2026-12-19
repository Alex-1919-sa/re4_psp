#!/bin/bash
# format.sh: clang-format over the port's own C and C++ (port/.clang-format). usage: port/tools/format.sh [--check]
cd "$(dirname "$0")/../.." || exit 1
command -v clang-format >/dev/null || { echo "format.sh: clang-format is not installed"; exit 1; }
mode=(-i)
[ "$1" = --check ] && mode=(--dry-run --Werror)
git ls-files port/glue port/src port/pspsys port/devtest | grep -E '\.(c|cpp|h|inl)$' | xargs clang-format "${mode[@]}"
