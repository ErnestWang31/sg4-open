#!/bin/sh
# Host tests for the SG4 firmware logic. Needs only a C compiler (cc).
# Usage: sh run_tests.sh [output folder]   (default: a temporary folder)
set -e
here=$(cd "$(dirname "$0")" && pwd)
out=${1:-$(mktemp -d)}
mkdir -p "$out"
cc -std=c11 -Wall -Wextra -Werror -O1 -I"$here/../src" \
   "$here/test_logic.c" "$here/../src/sg4_logic.c" -lm -o "$out/test_logic"
"$out/test_logic"
cc -std=c11 -Wall -Wextra -Werror -O1 -I"$here/../src" \
   "$here/gen_vectors.c" "$here/../src/sg4_logic.c" -o "$out/gen_vectors"
"$out/gen_vectors" "$out"
echo "vectors written to $out/vectors.bin and $out/vectors.json"
