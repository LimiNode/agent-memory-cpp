#!/usr/bin/env bash
set -eu
fixture="$(cd "$(dirname "$0")" && pwd)/score_probe.cpp"
cd "${1:-.}"
git rev-parse HEAD
g++ --version | head -1
work="$(mktemp -d)"
trap 'rm -f "$work/score_probe"; rmdir "$work"' EXIT
g++ -std=c++17 -O2 -DNDEBUG -Wall -Wextra -pedantic -ffunction-sections -fdata-sections -Isrc "$fixture" \
    src/agent_memory/index/{ExactVectorIndex,IVectorIndex,VectorSimilarityComputer}.cpp \
    src/agent_memory/domain/{Identifiers,Metadata,MetadataFilter}.cpp \
    src/agent_memory/embedding/embedding_types.cpp src/agent_memory/lexical/Lexical.cpp \
    -Wl,--gc-sections -o "$work/score_probe"
"$work/score_probe"
