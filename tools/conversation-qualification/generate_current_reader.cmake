# Only the research executable compiles this private copy of the exact reader.
# Fail on source drift rather than partially transplant a different algorithm.
file(READ "${READER}" code)
string(REPLACE "\r\n" "\n" code "${code}")
string(SHA256 actual "${code}")
if(NOT actual STREQUAL "d2ee225dd6cfb7d9ba2d9f077a54ad5dcc48279f9fa624cdac55cf18ca58afd0")
    message(FATAL_ERROR "Unexpected Current reader: ${actual}")
endif()

function(inject anchor replacement)
    string(FIND "${code}" "${anchor}" start)
    string(FIND "${code}" "${anchor}" end REVERSE)
    if(start LESS 0 OR NOT start EQUAL end)
        message(FATAL_ERROR "Non-unique hook in Current reader")
    endif()
    string(REPLACE "${anchor}" "${replacement}" changed "${code}")
    set(code "${changed}" PARENT_SCOPE)
endfunction()

inject([=[options.max_read_rows > 262144 || options.max_current_cache_bytes > 64 * kMiB]=]
       [=[options.max_read_rows > (current_experiment::scale ? 262146U : 262144U) ||
        options.max_current_cache_bytes > (current_experiment::scale ? 256U : 64U) * kMiB]=])
inject([=[const auto digest_prefix = value_digest_prefix(profile, TableKind::Events);
            for(std::uint64_t entry]=]
       [=[const auto digest_prefix = value_digest_prefix(profile, TableKind::Events);
#include "current_batch.ipp"
            for(std::uint64_t entry]=])
inject([=[auto selected = latest<true>(txn.handle(), profile, ref, EntryId{entry}, work, &fetched,]=]
       [=[auto selected = parallel ?
                    std::optional<EntryRef>{{ref, EntryId{entry}, EventRevision{std::uint64_t{1}}}} :
                    latest<true>(txn.handle(), profile, ref, EntryId{entry}, work, &fetched,]=])
inject([=[std::optional<RevisionRowView> row;
                for(;;) {]=]
       [=[std::optional<RevisionRowView> row;
                if(parallel) {
                    if(!first || entry - first == batch_size) fill(entry);
                    auto& slot = slots[entry - first];
                    work.prepare(sum(3U * slot.raw.size, object_reserve(profile.descriptor.codec)));
                    row = std::move(slot.row);
                } else for(;;) {]=])
if(FAST_AMCE)
    inject([=[const auto decode_input = [&](const RevisionRowView& row, const EntryRef& exact) {]=]
           [=[const auto decode_input = [&](const RevisionRowView& row, const EntryRef& exact,
            ConversationEnvelope* predecoded = nullptr) {]=])
    inject([=[auto envelope = decode(profile, row, exact, access.scope);]=]
           [=[auto envelope = predecoded ? std::move(*predecoded) : decode(profile, row, exact, access.scope);]=])
    inject([=[auto envelope = decode_input(*row, *selected);]=]
           [=[auto* ahead = parallel && slots[entry - first].predecoded ?
                    &*slots[entry - first].predecoded : nullptr;
                if(ahead) ++current_experiment::predecoded;
                auto envelope = decode_input(*row, *selected, ahead);]=])
endif()
file(CONFIGURE OUTPUT "${OUTPUT}" CONTENT "#include \"current_lanes.hpp\"\n${code}" @ONLY)
