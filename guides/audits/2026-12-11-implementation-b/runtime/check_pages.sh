#!/usr/bin/env bash
# Run from the reviewed source root.
set -eu
dir=$(mktemp -d)
trap 'rm -rf "$dir"' EXIT
"${CXX:-g++}" -std=c++17 -pthread -O2 -DNDEBUG -Wall -Wextra -Wpedantic -ffunction-sections -fdata-sections -Wl,--gc-sections -Isrc \
    "$(dirname "$0")"/current_pages.cpp src/agent_memory/storage/ConversationStore{,Internal}.cpp \
    src/agent_memory/domain/{ExternalObjectRef,KnowledgeUnit,Sha256,Conversation,conversation_codec,Artifact,Metadata,Resource}.cpp \
    -o "$dir/pages"
"$dir/pages"
