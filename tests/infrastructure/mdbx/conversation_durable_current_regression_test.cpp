#include <agent_memory/infrastructure/mdbx/MdbxConversationDurableInternal.hpp>
#include <mdbx_containers/common.hpp>

#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <iostream>
#include <new>
#include <stdexcept>
#include <string>

namespace am = agent_memory;
namespace cd = agent_memory::detail::conversation_durable;

namespace allocation_probe {
bool forbid_large = false;
constexpr std::size_t kLargeBytes = 64 * 1024;
}
void* operator new(std::size_t bytes) {
    if(allocation_probe::forbid_large && bytes >= allocation_probe::kLargeBytes) throw std::bad_alloc{};
    if(auto* result = std::malloc(bytes ? bytes : 1)) return result;
    throw std::bad_alloc{};
}
void* operator new[](std::size_t bytes) { return ::operator new(bytes); }
void operator delete(void* value) noexcept { std::free(value); }
void operator delete[](void* value) noexcept { std::free(value); }
void operator delete(void* value, std::size_t) noexcept { std::free(value); }
void operator delete[](void* value, std::size_t) noexcept { std::free(value); }

namespace {
constexpr std::uint64_t kKiB = 1024;
constexpr std::uint64_t kReadLiveBytes = 512 * kKiB;
cd::CurrentReadWork last_read_work;
void capture_read_work(const cd::CurrentReadWork& value) noexcept { last_read_work = value; }

void expect(bool value, const char* message) {
    if(!value) throw std::runtime_error(message);
}
void checked(int code) {
    if(code != MDBX_SUCCESS) throw std::runtime_error(mdbx_strerror(code));
}
am::ByteView view(const am::ByteBuffer& bytes) { return {bytes.data(), bytes.size()}; }
MDBX_val raw(am::ByteView bytes) { return {const_cast<std::uint8_t*>(bytes.data), bytes.size}; }
am::ConversationRef conversation() { return {"current-regression", am::ConversationId{std::uint64_t{1}}}; }
am::ConversationStoreAccess access() { return {am::ScopeId{"scope"}, "host-policy"}; }

struct Fixture final {
    std::filesystem::path path;
    std::shared_ptr<am::MdbxStorageContext> context;
    Fixture() {
        static std::uint64_t serial = 0;
        path = std::filesystem::temp_directory_path() / ("agent_memory_current_regression_" +
            std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()) + "_" +
            std::to_string(++serial) + ".mdbx");
        context = am::MdbxStorageContext::open(path.string(), false, 96);
    }
    ~Fixture() {
        context.reset();
        std::error_code error;
        std::filesystem::remove(path, error);
        std::filesystem::remove(path.string() + "-lck", error);
    }
    cd::DurableOptions options(bool initialize = false) const {
        MDBX_envinfo info{};
        checked(mdbx_env_info_ex(context->connection()->env_handle(), nullptr, &info, sizeof(info)));
        cd::DurableOptions result(context, conversation().allocation_namespace,
            {4, 4096, 64, 32 * 1024 * kKiB, 4096, 32 * 1024 * kKiB},
            {info.mi_geo.upper, info.mi_geo.grow});
        result.allow_initialize = initialize;
        result.descriptor.codec.max_objects = 128;
        return result;
    }
};

am::ConversationSourceObservation observation(std::uint64_t index) {
    am::ConversationSourceObservation result;
    result.conversation = conversation();
    result.scope = access().scope;
    result.producer = "current-regression-fixture";
    result.source.identity = am::ConversationSourceIdentity::ExternalEvent;
    result.source.event = am::ExternalObjectRef{"fixture", "instance", "run", "event", std::nullopt,
        am::ExternalObjectKey{std::to_string(index)}};
    result.source.revision = am::SourceRevisionId{"archive@1"};
    result.source.adapter_recipe = "current-regression-v1";
    result.source.evidence = {am::ArtifactBindingId{"archive"}, "records/" + std::to_string(index)};
    result.payload = am::ConversationSourceMessage{am::ConversationSourceMessageKind::Snapshot,
        {std::string{"root"}, {}}};
    return result;
}
am::EntryRef admit(cd::MdbxConversationDurable& store, const am::ConversationSourceObservation& input,
    am::InMemoryConversationImportSink* oracle = nullptr) {
    const auto actual = store.import_observation(access(), input);
    expect(actual.status == am::ConversationWriteStatus::Applied && actual.ref.has_value(), "durable admission");
    if(oracle) {
        const auto expected = oracle->import_observation(access(), input);
        expect(actual.status == expected.status && actual.ref == expected.ref &&
            actual.commit_generation == expected.commit_generation, "source admission oracle parity");
    }
    return *actual.ref;
}
am::ConversationImportOptions oracle_options() {
    am::ConversationImportOptions result;
    result.store.allocation_namespace = conversation().allocation_namespace;
    result.store.codec_limits.max_objects = 128;
    return result;
}
void same_current(const am::ConversationReadResult& actual, const am::ConversationReadResult& expected) {
    expect(actual.status == expected.status && actual.commit_generation == expected.commit_generation &&
        actual.output_bytes == expected.output_bytes && actual.visited_records == expected.visited_records &&
        actual.decoded_bytes == expected.decoded_bytes && actual.messages.size() == expected.messages.size(),
        "Current status/frontier/work oracle parity");
    for(std::size_t i = 0; i < actual.messages.size(); ++i) {
        const auto& a = actual.messages[i];
        const auto& b = expected.messages[i];
        expect(a.origin == b.origin && a.state == b.state && a.content_ref == b.content_ref && a.status == b.status &&
            a.is_snapshot_origin == b.is_snapshot_origin && a.content.has_value() == b.content.has_value(),
            "Current exact state oracle parity");
        if(a.content) expect(a.content->text == b.content->text && a.content->attachments == b.content->attachments,
            "Current content oracle parity");
    }
}
void create(cd::MdbxConversationDurable& store, am::InMemoryConversationImportSink* oracle = nullptr) {
    expect(store.create_conversation(access(), conversation()).status == am::ConversationWriteStatus::Applied,
        "create conversation");
    if(oracle) expect(oracle->create_conversation(access(), conversation()).status == am::ConversationWriteStatus::Applied,
        "create oracle conversation");
}

void long_edit_history_charges_retained_state_not_released_frames() {
    Fixture fixture;
    cd::MdbxConversationDurable writer(fixture.options(true));
    am::InMemoryConversationImportSink oracle(oracle_options());
    create(writer, &oracle);
    auto root = observation(0);
    std::get<am::ConversationSourceMessage>(root.payload).content.text = std::string(32 * kKiB, 'r');
    auto head = admit(writer, root, &oracle);
    for(std::uint64_t i = 1; i <= 48; ++i) {
        auto edit = observation(i);
        edit.payload = am::ConversationEdited{head, {std::string(32 * kKiB, static_cast<char>('a' + i % 26)), {}}};
        head = admit(writer, edit, &oracle);
    }
    auto options = fixture.options();
    options.max_live_bytes = kReadLiveBytes;
    cd::MdbxConversationDurable bounded(options);
    const auto actual = bounded.read_current(access(), conversation());
    expect(actual.status == am::ConversationReadStatus::Complete, "released edit frames must not exhaust live bytes");
    same_current(actual, oracle.history().read_current(access(), conversation()));
}

void long_restore_history_charges_only_concurrently_retained_content() {
    Fixture fixture;
    cd::MdbxConversationDurable writer(fixture.options(true));
    am::InMemoryConversationImportSink oracle(oracle_options());
    create(writer, &oracle);
    auto root = observation(0);
    std::get<am::ConversationSourceMessage>(root.payload).content.text = std::string(64 * kKiB, 'r');
    auto head = admit(writer, root, &oracle);
    auto retained = head;
    for(std::uint64_t i = 1; i <= 24; ++i) {
        auto deletion = observation(2 * i - 1);
        deletion.payload = am::ConversationTombstoned{head};
        head = admit(writer, deletion, &oracle);
        auto restore = observation(2 * i);
        restore.payload = am::ConversationRestored{head, retained};
        retained = head = admit(writer, restore, &oracle);
    }
    auto options = fixture.options();
    options.max_live_bytes = kReadLiveBytes;
    cd::MdbxConversationDurable bounded(options);
    const auto actual = bounded.read_current(access(), conversation());
    expect(actual.status == am::ConversationReadStatus::Complete, "replaced Restore content must not accumulate");
    same_current(actual, oracle.history().read_current(access(), conversation()));
}

void historical_frontier_stops_at_first_later_original() {
    Fixture fixture;
    cd::MdbxConversationDurable writer(fixture.options(true));
    create(writer);
    const auto root = admit(writer, observation(0));
    const auto expected = writer.read_current(access(), conversation());
    auto corrected = am::copy_conversation_envelope(writer.read_exact(access(), root).records.front().envelope);
    corrected.metadata.ref.revision = am::EventRevision{std::uint64_t{2}};
    std::get<am::ConversationSnapshotObserved>(std::get<am::ConversationPayload>(corrected.payload)).content.text = "later";
    expect(writer.correct(access(), corrected, root.revision, "later-correction").status ==
        am::ConversationWriteStatus::Applied, "later correction before appended suffix");
    for(std::uint64_t i = 1; i <= 256; ++i) admit(writer, observation(i));
    auto options = fixture.options();
    options.max_read_rows = 16;
    cd::QualificationHooks hooks;
    hooks.after_current_read = capture_read_work;
    cd::MdbxConversationDurable bounded(options, hooks);
    const auto actual = bounded.read_current_at(access(), conversation(), {}, expected.commit_generation);
    expect(actual.status == am::ConversationReadStatus::Complete, "future admission suffix must not consume old-frontier work");
    same_current(actual, expected);
    expect(last_read_work.physical_rows <= options.max_read_rows && last_read_work.frame_decodes == 1 &&
        last_read_work.decoded_bytes == actual.decoded_bytes && last_read_work.transaction_nanoseconds > 0,
        "qualification counters distinguish invisible suffix rows from frame decodes");
}

void historical_corrections_release_scratch_but_charge_reads() {
    using Store = cd::MdbxConversationDurable;
    using R = am::ConversationReadStatus;
    Fixture fixture;
    Store writer(fixture.options(true));
    create(writer);
    admit(writer, observation(1));
    const auto root = admit(writer, observation(2));
    auto options = fixture.options();
    options.max_live_bytes = kReadLiveBytes;
    cd::QualificationHooks hooks;
    hooks.after_current_read = capture_read_work;
    Store reader(options, hooks);
    am::ConversationReadLimits page;
    page.max_items = 1;
    const auto head = reader.read_current(access(), conversation(), page);
    expect(head.status == R::Partial && head.continuation, "pinned first page");
    const auto expected = reader.read_current(access(), conversation(), page, head.continuation);
    const auto baseline = last_read_work;
    expect(expected.status == R::Complete && expected.messages.size() == 1, "initial second page");

    auto next = am::copy_conversation_envelope(writer.read_exact(access(), root).records.front().envelope);
    constexpr std::uint64_t corrections = 24;
    for(std::uint64_t i = 0; i < corrections; ++i) {
        const auto previous = next.metadata.ref.revision;
        next.metadata.ref.revision = am::EventRevision{previous.value() + 1};
        std::get<am::ConversationSnapshotObserved>(std::get<am::ConversationPayload>(next.payload)).content.text =
            std::string(16 * kKiB, static_cast<char>('a' + i));
        expect(writer.correct(access(), next, previous, "later").status ==
            am::ConversationWriteStatus::Applied, "correction after page one");
    }
    const auto old = reader.read_current(access(), conversation(), page, head.continuation);
    expect(old.status == R::Complete, "released future revisions must not exhaust live bytes");
    same_current(old, expected);
    const auto work = last_read_work;
    expect(work.peak_live_bytes <= options.max_live_bytes && work.raw_bytes > baseline.raw_bytes &&
        work.physical_rows == baseline.physical_rows + 2 * corrections,
        "each skipped revision and its generation must still be charged");
    const auto refused = [&](cd::DurableOptions limited) {
        const auto result = Store(limited).read_current_at(access(), conversation(), page,
            head.commit_generation, head.messages.front().origin.entry.value());
        expect(result.status == R::BudgetExhausted && result.messages.empty(),
            "a genuinely exhausted budget must refuse the historical fold");
    };
    auto limited = options;
    limited.max_read_rows = work.physical_rows - 1;
    refused(limited);
    limited = options;
    limited.max_read_raw_bytes = work.raw_bytes - 1;
    refused(limited);
    limited = options;
    limited.max_live_bytes = work.peak_live_bytes - 1;
    refused(limited);
    same_current(reader.read_current(access(), conversation(), page, head.continuation), expected);
}

void large_restore_exact_live_byte_boundary() {
    Fixture fixture;
    cd::MdbxConversationDurable writer(fixture.options(true));
    create(writer);
    auto root = observation(0);
    std::get<am::ConversationSourceMessage>(root.payload).content.text = std::string(64 * kKiB, 'r');
    const auto original = admit(writer, root);
    auto edit = observation(1);
    edit.payload = am::ConversationEdited{original, {std::string{"small"}, {}}};
    const auto edited = admit(writer, edit);
    auto deletion = observation(2);
    deletion.payload = am::ConversationTombstoned{edited};
    const auto deleted = admit(writer, deletion);
    auto restore = observation(3);
    restore.payload = am::ConversationRestored{deleted, original};
    admit(writer, restore);
    const auto expected = writer.read_current(access(), conversation());
    std::uint64_t low = 0, high = 4 * 1024 * kKiB;
    while(low < high) {
        const auto middle = low + (high - low) / 2;
        auto options = fixture.options();
        options.max_live_bytes = middle;
        cd::MdbxConversationDurable bounded(options);
        if(bounded.read_current(access(), conversation()).status == am::ConversationReadStatus::Complete) high = middle;
        else low = middle + 1;
    }
    expect(low > 0 && low < 4 * 1024 * kKiB, "finite nonzero Restore live-byte boundary");
    auto options = fixture.options();
    options.max_live_bytes = low;
    cd::QualificationHooks hooks;
    hooks.after_current_read = capture_read_work;
    cd::MdbxConversationDurable exact(options, hooks);
    same_current(exact.read_current(access(), conversation()), expected);
    expect(last_read_work.peak_live_bytes == low, "exact logical peak live-byte budget is accepted");
    --options.max_live_bytes;
    cd::MdbxConversationDurable below(options, hooks);
    const auto refused = below.read_current(access(), conversation());
    expect(refused.status == am::ConversationReadStatus::BudgetExhausted && refused.messages.empty(),
        "one-below Restore live-byte boundary never exposes an incomplete fold");
    expect(last_read_work.peak_live_bytes <= options.max_live_bytes, "one-below refusal does not reserve over budget");
    options.max_live_bytes = 64 * kKiB;
    cd::MdbxConversationDurable preparation(options, hooks);
    allocation_probe::forbid_large = true;
    am::ConversationReadResult preparation_result;
    try { preparation_result = preparation.read_current(access(), conversation()); }
    catch(...) { allocation_probe::forbid_large = false; throw; }
    allocation_probe::forbid_large = false;
    expect(preparation_result.status == am::ConversationReadStatus::BudgetExhausted &&
        preparation_result.messages.empty() && last_read_work.frame_decodes == 0,
        "live preparation refuses before oversized owning frame/content allocation");
    std::cout << "large_restore_min_live_bytes=" << low << '\n';
}

void stored_forward_ancestry_is_corruption() {
    Fixture fixture;
    cd::MdbxConversationDurable writer(fixture.options(true));
    create(writer);
    const auto root = admit(writer, observation(0));
    auto edit = observation(1);
    edit.payload = am::ConversationEdited{root, {std::string{"edit"}, {}}};
    const auto edited = admit(writer, edit);
    const auto later = admit(writer, observation(2));
    {
        auto txn = fixture.context->connection()->transaction(mdbxc::TransactionMode::WRITABLE);
        MDBX_dbi meta{}, events{};
        checked(mdbx_dbi_open(txn.handle(), "agent_memory_conversation_meta_v1", MDBX_DB_DEFAULTS, &meta));
        checked(mdbx_dbi_open(txn.handle(), "agent_memory_conversation_events_v1", MDBX_DB_DEFAULTS, &events));
        const auto profile_key = cd::encode_profile_key();
        auto key = raw(view(profile_key));
        MDBX_val value{};
        checked(mdbx_get(txn.handle(), meta, &key, &value));
        const auto profile = cd::decode_profile_value({static_cast<const std::uint8_t*>(value.iov_base), value.iov_len});
        const auto revision_key = cd::encode_revision_key({edited.conversation.id, edited.entry, edited.revision});
        key = raw(view(revision_key));
        checked(mdbx_get(txn.handle(), events, &key, &value));
        const auto body = cd::unwrap_value(profile, cd::TableKind::Events, view(revision_key),
            {static_cast<const std::uint8_t*>(value.iov_base), value.iov_len});
        auto row = cd::decode_revision_row(body);
        auto envelope = am::deserialize_conversation_envelope(view(row.frame));
        std::get<am::ConversationEdited>(std::get<am::ConversationPayload>(envelope.payload)).affected = later;
        row.frame = am::serialize_conversation_envelope(envelope);
        const auto encoded = cd::encode_revision_row(row);
        const auto wrapped = cd::wrap_value(profile, cd::TableKind::Events, view(revision_key), view(encoded));
        value = raw(view(wrapped));
        checked(mdbx_put(txn.handle(), events, &key, &value, MDBX_UPSERT));
        txn.commit();
    }
    auto successor = observation(3);
    successor.payload = am::ConversationTombstoned{edited};
    try { static_cast<void>(writer.import_observation(access(), successor)); }
    catch(const cd::CodecError& error) {
        expect(error.code() == cd::CodecCode::Corruption, "stored forward ancestry corruption category");
        return;
    }
    throw std::runtime_error("stored forward ancestry must not be admitted as a different chain");
}
} // namespace

int main(int argc, char** argv) {
    try {
        const auto run = [&](const char* name, void (*test)()) {
            if(argc == 1 || (argc == 2 && std::string{argv[1]} == name)) test();
        };
        run("long_edit", long_edit_history_charges_retained_state_not_released_frames);
        run("long_restore", long_restore_history_charges_only_concurrently_retained_content);
        run("historical_frontier", historical_frontier_stops_at_first_later_original);
        run("historical_corrections", historical_corrections_release_scratch_but_charge_reads);
        run("large_restore", large_restore_exact_live_byte_boundary);
        run("corrupt_ancestry", stored_forward_ancestry_is_corruption);
        std::cout << "Current retained-memory/frontier/ancestry regressions passed\n";
        return 0;
    } catch(const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
