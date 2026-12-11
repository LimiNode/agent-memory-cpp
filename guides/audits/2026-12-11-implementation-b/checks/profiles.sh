#!/usr/bin/env bash
# Run at #747 or #762 with pinned flat dependencies. Supply a fresh source checkout.
set -eu
src=$(cd "$(dirname "$0")" && pwd)
d=$(mktemp -d)
trap 'rm -rf "$d"' EXIT
gcc -std=gnu11 -O1 -DNDEBUG -pthread -c external/libmdbx/mdbx.c -o "$d/mdbx.o"
g++ -std=c++17 -O1 -DNDEBUG -pthread -ffunction-sections -fdata-sections -Wl,--gc-sections \
    -DAGENT_MEMORY_HAS_MDBX=1 -Isrc -Iexternal/libmdbx -Iexternal/mdbx-containers/include \
    "$src/profiles.cpp" src/agent_memory/infrastructure/mdbx/Mdbx{StorageContext,DurableRecordStore}.cpp \
    src/agent_memory/storage/DurableRecordStore.cpp src/agent_memory/domain/{ExternalObjectRef,KnowledgeUnit,Sha256}.cpp \
    "$d/mdbx.o" -o "$d/profiles"
timeout 60 "$d/profiles" "$d/host"
