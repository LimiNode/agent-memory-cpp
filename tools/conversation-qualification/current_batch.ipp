// Injected only into the build-directory copy of Impl::current, inside the
// transaction. Eligibility is deliberately narrow; historical/corrected or
// small-budget requests retain the exact serial reader and refusal semantics.
const auto entries = profile.entry_count;
const bool parallel = current_experiment::lanes && entries && entries <= 131072 &&
    profile.conversation_count == 1 && stream->created_generation == 1 &&
    stream->next_entry == entries + 1 && frontier == profile.generation &&
    profile.revision_count == entries && profile.generation == entries + 1 &&
    options.max_read_rows >= 2 + 2 * entries && options.max_read_raw_bytes >= 256 * kMiB &&
    options.max_live_bytes >= 256 * kMiB && limits.max_visited_records >= 2 * entries &&
    limits.max_decoded_bytes >= 256 * kMiB && !work.phase_profile;

struct Slot final {
    ByteView raw, generation;
    RevisionRowView row;
#ifdef CURRENT_SMALL_AMCE
    std::optional<ConversationEnvelope> predecoded;
#endif
};
#ifdef CURRENT_SMALL_AMCE
constexpr std::size_t batch_size = 512;
#else
constexpr std::size_t batch_size = 1024;
#endif
std::vector<Slot> slots;
std::uint64_t first = 0;
std::optional<Cursor> generation_cursor;
std::optional<current_experiment::Team> team;
#ifdef CURRENT_SMALL_AMCE
// Optional, bounded parallel AMCE decoding after complete row authentication.
// No cursor, transaction, or mutable accounting state is shared with a worker.
// Use only the smaller local profile for predecode, never to reject a row.
constexpr std::uint64_t small_frame = 1024;
auto bounded = profile.descriptor.codec;
bounded.max_objects = std::min<std::size_t>(bounded.max_objects, 64);
if(parallel) {
    // At most one bounded batch; if the small decode cannot be used, the
    // normal decode with the original profile runs in order on the owner.
    work.prepare(sum(batch_size * (sizeof(Slot) + 3 * small_frame + object_reserve(bounded)) + 16384,
        current_experiment::lanes * (2 * kMaxGenerationValueBytes + 4096)));
#else
if(parallel) {
    // At most one bounded batch; only fixed-width fields and authenticated
    // frame views survive validation. Envelope decoding remains ordered.
    work.prepare(sum(batch_size * sizeof(Slot) + 16384,
        current_experiment::lanes * (2 * kMaxGenerationValueBytes + 4096)));
#endif
    slots.resize(batch_size);
    generation_cursor.emplace(txn.handle(), dbis[1], nullptr);
    MDBX_stat stats{};
    checked(mdbx_dbi_stat(txn.handle(), dbis[1], &stats, sizeof(stats)));
    if(stats.ms_entries != 2 * entries + 1) corrupt();
    team.emplace(current_experiment::lanes, [&slots, &first, &ref, &profile, &digest_prefix
#ifdef CURRENT_SMALL_AMCE
        , &access, &bounded
#endif
    ](std::size_t i) {
        auto& slot = slots[i];
        const auto id = first + i;
        const EntryId entry{id};
        const EventRevision revision{std::uint64_t{1}};
        const auto key = revision_key_bytes({ref.id, entry, revision});
        const auto generation_key = generation_key_bytes(id + 1);
        slot.row = stored([&] {
            return decode_revision_row_view(unwrap_value(profile, TableKind::Events, view(key),
                slot.raw, kMaxPhysicalBytes, nullptr, &digest_prefix));
        });
        if(slot.row.generation != id + 1 || slot.row.receipt || !profile.quotas.revisions_per_entry) corrupt();
        const auto generation = stored([&] {
            return decode_generation_row(unwrap_value(profile, TableKind::Events, view(generation_key),
                slot.generation, kMaxPhysicalBytes, nullptr, &digest_prefix));
        });
        if(generation.kind != GenerationKind::Import || generation.conversation != ref ||
            !generation.entry || generation.entry->first != entry || generation.entry->second != revision) corrupt();
#ifdef CURRENT_SMALL_AMCE
        slot.predecoded.reset();
        if(slot.row.frame.size <= small_frame) {
            try {
                auto env = deserialize_conversation_envelope(view(slot.row.frame), {bounded, true});
                if(env.metadata.ref != EntryRef{ref, entry, revision} ||
                    env.metadata.scope.value() != access.scope.value()) corrupt();
                slot.predecoded.emplace(std::move(env));
            } catch(const ConversationCodecError& error) {
                if(error.code() != ConversationCodecCode::ResourceLimit) corrupt();
            }
        }
#endif
    });
}

const auto fill = [&](std::uint64_t begin) {
    first = begin;
    const auto count = std::min<std::uint64_t>(batch_size, entries - begin + 1);
    for(std::size_t i = 0; i < count; ++i) {
        const auto id = first + i;
        const auto fetch = [&](Cursor& cursor, const auto& expected, std::uint64_t max) {
            auto k = val(view(expected));
            MDBX_val v{};
            const auto code = mdbx_cursor_get(cursor.handle(), &k, &v, id == 1 ? MDBX_SET_KEY : MDBX_NEXT);
            if(code == MDBX_NOTFOUND) corrupt();
            checked(code);
            work.visit(view(k), view(v), max);
            if(k.iov_len != expected.size() || std::memcmp(k.iov_base, expected.data(), expected.size())) corrupt();
            return view(v);
        };
        slots[i].raw = fetch(current_cursor,
            revision_key_bytes({ref.id, EntryId{id}, EventRevision{std::uint64_t{1}}}),
            profile.descriptor.codec.max_frame_bytes + kRevisionValueOverheadBytes);
        slots[i].generation = fetch(*generation_cursor, generation_key_bytes(id + 1), kMaxGenerationValueBytes);
    }
    team->validate(count);
};
