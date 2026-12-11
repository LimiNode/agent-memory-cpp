#!/usr/bin/env bash
# Run from the reviewed source root. No project files are changed.
set -eu
dir=$(mktemp -d)
trap 'rm -rf "$dir"' EXIT
cxx=${CXX:-g++}
flags=(-std=c++17 -pthread -O2 -DNDEBUG -Wall -Wextra -Wpedantic -ffunction-sections -fdata-sections -Wl,--gc-sections -Isrc -Itests/storage)
testfile=tests/storage/durable_record_store_test.cpp
test "$(grep -c 'std::launch::async' "$testfile")" = 3
sed 's/std::launch::async/std::launch::deferred/g' "$testfile" > "$dir/deferred.cpp"
for source in src/agent_memory/storage/DurableRecordStore.cpp src/agent_memory/domain/{ExternalObjectRef,KnowledgeUnit,Sha256}.cpp; do
    "$cxx" "${flags[@]}" -c "$source" -o "$dir/$(basename "$source").o"
done
for variant in "$testfile" "$dir/deferred.cpp"; do
    "$cxx" "${flags[@]}" "$variant" "$dir"/*.o -o "$dir/check"
    "$dir/check"
    printf '%s completed with status 0\n' "$(basename "$variant")"
done
