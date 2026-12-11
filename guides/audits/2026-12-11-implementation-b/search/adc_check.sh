#!/usr/bin/env bash
set -eu
fixture="$(cd "$(dirname "$0")" && pwd)/adc_mixed.cpp"
cd "${1:-.}"
idx=src/agent_memory/index
work="$(mktemp -d)"
trap 'rm -f "$work"/{original.cpp,ordinal.cpp,table.cpp,impl.o,base,mixed}; rmdir "$work"' EXIT
cp "$idx/Thq4IntervalAdcInternal.cpp" "$work/original.cpp"
sed 's/thq4_packed_level(code.data, i)/thq4_packed_level(code.data, 0)/' "$work/original.cpp" > "$work/ordinal.cpp"
sed 's/prepared\[i\]\[thq4_packed_level/prepared[0][thq4_packed_level/' "$work/original.cpp" > "$work/table.cpp"
for version in original ordinal table; do
    flags=(-std=c++17 -O2 -DNDEBUG -Wall -Wextra -pedantic -Isrc -I"$idx")
    g++ "${flags[@]}" -c "$work/$version.cpp" -o "$work/impl.o"
    g++ "${flags[@]}" "$work/impl.o" tests/index/thq4_interval_adc_test.cpp -o "$work/base"
    g++ "${flags[@]}" "$work/impl.o" "$fixture" -o "$work/mixed"
    echo "$version"
    base=0
    mixed=0
    "$work/base" || base=$?
    "$work/mixed" || mixed=$?
    echo "existing_exit=$base mixed_exit=$mixed"
    test "$base" -eq 0
    if test "$version" = original; then test "$mixed" -eq 0; else test "$mixed" -eq 1; fi
done
