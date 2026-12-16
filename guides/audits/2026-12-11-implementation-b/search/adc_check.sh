#!/usr/bin/env bash
set -eu

root="$(cd "${1:-.}" && pwd)"
source="$root/src/agent_memory/index/Thq4IntervalAdcInternal.cpp"
test="$root/tests/index/thq4_interval_adc_test.cpp"
mixed="$root/guides/audits/2026-12-11-implementation-b/search/adc_mixed.cpp"
sha="$root/src/agent_memory/domain/Sha256.cpp"
if [ "$#" -ge 2 ]; then
    scratch="$2"
else
    common_dir="$(git -C "$root" rev-parse --path-format=absolute --git-common-dir)"
    scratch="$(dirname "$common_dir")/.tmp"
fi
mkdir -p "$scratch"
work="$(mktemp -d "$scratch/agent-memory-adc-XXXXXXXX")"
trap 'rm -rf "$work"' EXIT

cp "$source" "$work/original.cpp"
sed 's/thq4_packed_level(code.data, i)/thq4_packed_level(code.data, 0)/g' \
    "$work/original.cpp" > "$work/fixed-coordinate.cpp"
sed 's/prepared\[i\]\[thq4_packed_level/prepared[0][thq4_packed_level/g' \
    "$work/original.cpp" > "$work/fixed-lut.cpp"

flags=(-std=c++17 -O2 -DNDEBUG -Wall -Wextra -pedantic -I"$root/src" -I"$root/src/agent_memory/index")
for variant in original fixed-coordinate fixed-lut; do
    g++ "${flags[@]}" -c "$work/$variant.cpp" -o "$work/$variant-adc.o"
    g++ "${flags[@]}" -c "$sha" -o "$work/$variant-sha.o"
    g++ "${flags[@]}" "$work/$variant-adc.o" "$work/$variant-sha.o" "$test" -o "$work/$variant-base"
    g++ "${flags[@]}" "$work/$variant-adc.o" "$work/$variant-sha.o" "$mixed" -o "$work/$variant-mixed"
    base=0; mixed_exit=0
    "$work/$variant-base" || base=$?
    "$work/$variant-mixed" || mixed_exit=$?
    echo "$variant existing_exit=$base mixed_exit=$mixed_exit"
    if test "$variant" = original; then
        test "$base" -eq 0
        test "$mixed_exit" -eq 0
    else
        test "$base" -eq 1
        test "$mixed_exit" -eq 1
    fi
done
