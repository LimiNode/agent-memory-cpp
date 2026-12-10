#!/usr/bin/env python3
"""Generate a research-only timed copy of one exact pinned writer."""

import hashlib
from pathlib import Path
import sys


ORIGINAL = "MdbxPersistentLexicalIndex"
PROFILED = "ProfiledFlatWriter"
CPP_SHA = "551c95c976fd1a6d6c1cb7046987f08460df37f960b0a58e391134a43246caf2"
HPP_SHA = "042a0215f20defcf76ccd4fbc46df439ff275186d2fe328f1b2dae136097d960"


def pinned(backend, suffix, expected):
    source = (backend / f"{ORIGINAL}.{suffix}").read_text(encoding="utf-8")
    if hashlib.sha256(source.encode()).hexdigest() != expected:
        raise ValueError(f"{ORIGINAL}.{suffix} drifted; review instrumentation")
    return source


def replace(source, old, new, count=1):
    if source.count(old) != count:
        raise ValueError(f"source transform expected {count} anchors: {old}")
    return source.replace(old, new)


def timed_expression(source, expression, stage, count=1):
    return replace(source, expression,
        "timed<" + stage + ">([&] { return " + expression + "; })", count)


def generate(backend):
    source = pinned(backend, "cpp", CPP_SHA)
    header = pinned(backend, "hpp", HPP_SHA)
    first = header.index("class MdbxPersistentLexicalIndex final {")
    after = header.index("} // namespace agent_memory", first)
    declaration = header[first:after].replace(ORIGINAL + "(", PROFILED + "(")
    declaration = declaration.replace(ORIGINAL + " final", PROFILED + " final")
    declaration = declaration.replace(ORIGINAL + "&", PROFILED + "&")
    first = source.index("    StoredState read_state(Transaction& txn) const {")
    after = source.index("    void validate_state_limits(", first)
    reader = source[first:after]
    reader = timed_expression(reader, "table.find(key, txn)", "FetchCopy")
    reader = replace(reader, "        if(!stored) {",
                     "        if(active) active->bytes_in = stored ? stored->size() : 0U;\n"
                     "        if(!stored) {")
    reader = timed_expression(reader, "deserialize_state(*stored, decode_limits())", "Decode")
    reader = replace(reader,
        "        validate_descriptor_match(descriptor, state.descriptor);\n"
        "        validate_state_limits(state);",
        "        timed<OldValidate>([&] {\n"
        "            validate_descriptor_match(descriptor, state.descriptor);\n"
        "            validate_state_limits(state);\n"
        "        });\n"
        "        if(active) {\n"
        "            active->units = state.units.size();\n"
        "            active->dictionary = state.token_dictionary.size();\n"
        "        }")
    source = source[:first] + reader + source[after:]

    first = source.index(f"void {ORIGINAL}::upsert(")
    after = source.index(f"void {ORIGINAL}::clear()", first)
    writer = source[first:after]
    expressions = (
        ("m_impl->context->connection()->transaction(mdbxc::TransactionMode::WRITABLE)", "WriterOpen", 2),
        ("rebuild_index(state)", "Replay", 2),
        ("index.erase(unit_id)", "Apply", 1),
        ("index.token_dictionary_for_storage()", "ExportDictionary", 2),
        ("serialize_state(state)", "Serialize", 2),
    )
    for expression, stage, count in expressions:
        writer = timed_expression(writer, expression, stage, count)
    statements = (
        ("m_impl->validate_input_limits(input, state)", "InputValidate", 1),
        ("index.upsert(input, expected_current)", "Apply", 1),
        ("m_impl->validate_state_limits(state)", "NewValidate", 2),
        ("m_impl->table.insert_or_assign(m_impl->key, payload, txn)", "Put", 2),
        ("txn.commit()", "Commit", 2),
    )
    for statement, stage, count in statements:
        writer = replace(writer, statement + ";",
            "timed<" + stage + ">([&] { " + statement + "; });", count)
    writer = replace(writer, "    if(payload.size() >",
        "    if(active) active->bytes_out = payload.size();\n    if(payload.size() >", 2)
    source = source[:first] + writer + source[after:]
    source = replace(source, f'#include "{ORIGINAL}.hpp"',
                     '#include "profiled_flat.hpp"\n#include "profile.hpp"')
    source = replace(source, "namespace agent_memory {\nnamespace {",
                     "namespace agent_memory {\nusing namespace flat_write_research;\nnamespace {")
    source = source.replace(ORIGINAL + "::", PROFILED + "::")
    source = source.replace(ORIGINAL + "(", PROFILED + "(")
    return {
        "profiled_flat.hpp": f'#include "{ORIGINAL}.hpp"\nnamespace agent_memory {{\n'
                              + declaration + "} // namespace agent_memory\n",
        "profiled_flat.cpp": source,
    }


if __name__ == "__main__":
    backend_dir, build_dir = map(Path, sys.argv[1:])
    for name, output in generate(backend_dir).items():
        path = build_dir / name
        data = output.encode()
        if not path.exists() or path.read_bytes() != data:
            path.write_bytes(data)
