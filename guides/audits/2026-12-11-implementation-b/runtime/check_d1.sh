#!/usr/bin/env bash
# Run at #750. Pass its pinned ADELIA root and the reviewed main source root.
set -eu
dir=$(mktemp -d)
trap 'rm -rf "$dir"' EXIT
adapter=tools/adelia-d1-record-adapter
adelia=$1
reference=$2
{
    printf '%s\n' '#include "adapter.hpp"' '#include <adelia/workflow/checkpoint_codec.hpp>' '#include <iostream>' '#include <stdexcept>'
    # Reuse the exact coordinator and D1 proposal builders from #750.
    sed -n '28p;30,33p;36,114p' "$adapter/fixture.cpp"
    cat <<'CPP'
int main() {
    const auto native = transition();
    std::cout << "fixed plan bytes: " << native.appends.at(0).canonical_payload.size() << ' '
              << native.appends.at(2).canonical_payload.size() << '\n';
    am::RecordStoreOptions options{scope};
    options.identity = identity;
    am::InMemoryDurableRecordStore journal(options);
    auto batch = seed();
    for (int index = 1; index < 64; ++index)
        batch.expected_heads.push_back({d1::DurableStreamId{"guard-" + std::to_string(index)}, 1, {}});
    Adapter original(journal, scope, identity);
    require(value(original.append(batch), "write").status == d1::MutationStatus::Committed, "unexpected refusal");
    const auto first = original.reconcile(batch);
    am::RecordReadLimits limits;
    limits.max_items = 65;
    Adapter second(journal, scope, identity, limits);
    require(second.reconcile(batch) == Reconciliation::OriginalCommitted, "unexpected outcome at 65");
    std::cout << "committed, 64=" << (first == Reconciliation::EvidenceUnavailable ? "EvidenceUnavailable" : "other")
              << " 65=OriginalCommitted\n";
}
CPP
} > "$dir/d1.cpp"
"${CXX:-g++}" -std=c++17 -pthread -DNDEBUG -O1 -ffunction-sections -fdata-sections -Wl,--gc-sections \
    -I"$reference/src" -I"$adapter" -I"$adelia/src" "$dir/d1.cpp" "$adapter/adapter.cpp" \
    "$adelia"/src/adelia/{durable/protocol,core/digest,core/graph,core/time,workflow/ir,workflow/checkpoint_codec,workflow/coordinator,workflow/join}.cpp \
    "$reference"/src/agent_memory/storage/DurableRecordStore.cpp "$reference"/src/agent_memory/domain/{ExternalObjectRef,KnowledgeUnit,Sha256}.cpp \
    -o "$dir/check"
"$dir/check"
