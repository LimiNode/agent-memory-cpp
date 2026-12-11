#!/usr/bin/env bash
# Run from the #747 source root with its pinned libmdbx and mdbx-containers.
set -eu
dir=$(mktemp -d)
trap 'rm -rf "$dir"' EXIT
"${CC:-gcc}" -std=gnu11 -O1 -DNDEBUG -pthread -c external/libmdbx/mdbx.c -o "$dir/mdbx.o"
"${CXX:-g++}" -std=c++17 -O1 -pthread -DNDEBUG -ffunction-sections -fdata-sections -Wl,--gc-sections \
    -DAGENT_MEMORY_HAS_MDBX=1 -Isrc -Iexternal/libmdbx -Iexternal/mdbx-containers/include \
    "$(dirname "$0")"/record_limits.cpp src/agent_memory/infrastructure/mdbx/Mdbx{StorageContext,DurableRecordStore}.cpp \
    src/agent_memory/storage/DurableRecordStore.cpp src/agent_memory/domain/{ExternalObjectRef,KnowledgeUnit,Sha256}.cpp \
    "$dir/mdbx.o" -o "$dir/run"
"$dir/run" "$dir"
