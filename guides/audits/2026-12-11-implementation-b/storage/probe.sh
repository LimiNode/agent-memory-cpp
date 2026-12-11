#!/usr/bin/env bash
# Run from the top of the source checkout with pinned submodules available.
set -euo pipefail
src=$(cd "$(dirname "$0")" && pwd)
d=$(mktemp -d)
printf 'Probe files remain at %s\n' "$d" >&2
gcc -std=gnu11 -O0 -DNDEBUG -DMDBX_BUILD_FLAGS='"audit"' \
    -c external/libmdbx/mdbx.c -o "$d/mdbx.o"
flags=(-std=c++17 -O1 -DNDEBUG -DAGENT_MEMORY_HAS_MDBX=1 -Isrc
       -Iexternal/libmdbx -Iexternal/mdbx-containers/include)
common=(src/agent_memory/domain/{Artifact,Sha256}.cpp
        src/agent_memory/storage/FileRawBlobStore.cpp
        src/agent_memory/infrastructure/mdbx/{MdbxArtifactCatalog,MdbxStorageContext}.cpp)
for file in "${common[@]}"; do
    g++ "${flags[@]}" -c "$file" -o "$d/$(basename "${file%.cpp}").o"
done
wrap=_ZN12agent_memory17Sha256Accumulator6updateESt17basic_string_viewIcSt11char_traitsIcEE
g++ "${flags[@]}" -DCOUNT_BYTES -Wl,--wrap="$wrap" "$src/catalog_probe.cpp" \
    "$d"/*.o -pthread -o "$d/catalog_probe"
g++ "${flags[@]}" "$src/catalog_geometry.cpp" "$d"/*.o -pthread -o "$d/geometry"
g++ "${flags[@]}" "$src/catalog_intent.cpp" "$d"/*.o -pthread -o "$d/intent"
g++ "${flags[@]}" -ffunction-sections "$src/identity_reserve.cpp" \
    src/agent_memory/storage/StorageIdentityMapping.cpp \
    src/agent_memory/infrastructure/mdbx/MdbxStorageIdentityMapping.cpp \
    src/agent_memory/domain/{Identifiers,CanonicalContent}.cpp \
    "$d"/*.o -pthread -Wl,--gc-sections -o "$d/reserve"
"$d/geometry" "$d/geometry-db"
"$d/reserve" "$d/reserve-db"
failed=0
"$d/intent" "$d/intent-db" || failed=1
"$d/catalog_probe" "$d/new" || failed=1
exit "$failed"
