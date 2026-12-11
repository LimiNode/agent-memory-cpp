#!/usr/bin/env bash
set -eu
fixture="$(cd "$(dirname "$0")" && pwd)/${SOURCE:-retired.cpp}"
cd "${1:-.}"
d="$(mktemp -d)"
echo "Fresh scratch directory: $d" >&2
gcc -std=gnu11 -O0 -DNDEBUG -DMDBX_BUILD_FLAGS='"audit"' -c external/libmdbx/mdbx.c -o "$d/mdbx.o"
flags=(-std=c++17 -O1 -DNDEBUG -DAGENT_MEMORY_HAS_MDBX=1 -Isrc -Iexternal/libmdbx
       -Iexternal/mdbx-containers/include -Isrc/agent_memory/infrastructure/mdbx
       -ffunction-sections -fdata-sections)
src=src/agent_memory
for file in "$src"/domain/{Identifiers,KnowledgeUnit,SearchProjection,Sha256}.cpp \
            "$src"/lexical/{Lexical,FlatLexicalIndex,ITokenizer,Tokenizer,StandardTokenizer,PersistentLexicalIndex}.cpp \
            "$src"/infrastructure/mdbx/{MdbxStorageContext,MdbxPersistentLexicalIndex}.cpp \
            "$src"/retrieval/Retrieval.cpp "$fixture"; do
    g++ "${flags[@]}" -c "$file" -o "$d/$(basename "${file%.cpp}").o"
done
adapter="${2:-$src/infrastructure/mdbx/MdbxPersistentLexicalCandidateAdapter.cpp}"
g++ "${flags[@]}" "$adapter" "$d"/*.o -Wl,--gc-sections -pthread -o "$d/probe"
"$d/probe" "$d/fresh.mdbx"
