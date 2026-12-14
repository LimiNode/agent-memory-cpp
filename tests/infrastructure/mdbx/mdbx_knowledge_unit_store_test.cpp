#include <agent_memory/infrastructure/mdbx/MdbxKnowledgeUnitStore.hpp>
#include <agent_memory/infrastructure/mdbx/MdbxStorageErrors.hpp>

#if AGENT_MEMORY_HAS_MDBX

#include <mdbx_containers/KeyValueTable.hpp>

#include <chrono>
#include <cstdint>
#include <exception>
#include <filesystem>
#include <iomanip>
#include <limits>
#include <locale>
#include <stdexcept>
#include <string>
#include <sstream>
#include <thread>
#include <vector>

namespace {

    void expect(bool condition, const char* message) {
        if(!condition) throw std::runtime_error(message);
    }

    std::filesystem::path test_path() {
        const auto nonce = std::chrono::steady_clock::now().time_since_epoch().count();
        return std::filesystem::temp_directory_path() /
            ("agent_memory_m0_knowledge_units_" + std::to_string(nonce) + ".mdbx");
    }

    agent_memory::ResourceBodyDigest make_body_digest(std::uint8_t seed) {
        agent_memory::ResourceBodyDigest digest;
        for(std::size_t index = 0; index < digest.bytes.size(); ++index) {
            digest.bytes[index] = static_cast<std::uint8_t>(seed + index);
        }
        return digest;
    }

    agent_memory::SourceRefSummary make_source(
        const agent_memory::ResourceId& resource_id,
        std::uint64_t generation,
        std::uint8_t digest_seed
    ) {
        agent_memory::SourceRefSummary summary;
        summary.resource_id = resource_id;
        summary.resource_revision = agent_memory::ResourceRevisionRef{
            resource_id,
            generation,
            make_body_digest(digest_seed)
        };
        summary.uri = "https://example.test/source#section";
        summary.excerpt = agent_memory::TextRange{4, 12};
        summary.confidence = 0.9;
        summary.preview = "durable source preview";
        summary.quote_hash = agent_memory::compute_quote_hash(summary.preview);
        return summary;
    }

    agent_memory::KnowledgeUnitCreateRequest make_request(
        std::string scope,
        std::uint8_t content_seed,
        std::string display
    ) {
        agent_memory::KnowledgeUnitCreateRequest request;
        request.kind = agent_memory::KnowledgeUnitKind::Chunk;
        request.scope_id = agent_memory::ScopeId{std::move(scope)};
        request.primary_text = "The durable lexical memory slice.";
        request.display_text = std::move(display);
        request.content_hash_recipe_version = 2;
        request.sources.push_back(make_source(
            agent_memory::ResourceId{"resource:manual"},
            7,
            content_seed
        ));
        request.created_at_ms = 100;
        request.observed_at_ms = 120;
        request.priority_weight = 0.5;
        request.content_hash = agent_memory::compute_chunk_content_hash(
            request.scope_id, request.primary_text, request.sources,
            request.content_hash_recipe_version
        );
        return request;
    }

    agent_memory::KnowledgeUnitCreateRequest make_request_for_source(
        std::string scope,
        agent_memory::ResourceId resource_id,
        std::uint64_t generation,
        std::uint8_t content_seed,
        std::string display
    ) {
        agent_memory::KnowledgeUnitCreateRequest request;
        request.kind = agent_memory::KnowledgeUnitKind::Chunk;
        request.scope_id = agent_memory::ScopeId{std::move(scope)};
        request.primary_text = "The durable lexical memory slice.";
        request.display_text = std::move(display);
        request.content_hash_recipe_version = 2;
        request.sources.push_back(make_source(
            resource_id,
            generation,
            content_seed
        ));
        request.created_at_ms = 100;
        request.observed_at_ms = 120;
        request.priority_weight = 0.5;
        request.content_hash = agent_memory::compute_chunk_content_hash(
            request.scope_id, request.primary_text, request.sources,
            request.content_hash_recipe_version
        );
        return request;
    }

    agent_memory::KnowledgeUnitEnvelope make_envelope(
        std::string scope,
        std::uint8_t content_seed,
        std::uint64_t id,
        std::string display
    ) {
        auto request = make_request(std::move(scope), content_seed, std::move(display));
        agent_memory::KnowledgeUnitEnvelope envelope;
        envelope.id = agent_memory::KnowledgeUnitId{id};
        envelope.kind = request.kind;
        envelope.scope_id = std::move(request.scope_id);
        envelope.primary_text = std::move(request.primary_text);
        envelope.display_text = std::move(request.display_text);
        envelope.sources = std::move(request.sources);
        envelope.created_at_ms = request.created_at_ms;
        envelope.updated_at_ms = request.created_at_ms;
        envelope.observed_at_ms = request.observed_at_ms;
        envelope.revision = 1;
        envelope.content_hash = *request.content_hash;
        envelope.content_hash_recipe_version = request.content_hash_recipe_version;
        envelope.priority_weight = request.priority_weight;
        return envelope;
    }

    std::string encode_legacy_index(const std::vector<std::uint64_t>& ids) {
        std::string payload;
        const auto append = [&payload](std::string_view value) {
            payload += std::to_string(value.size());
            payload.push_back(':');
            payload.append(value.data(), value.size());
        };
        append(std::to_string(ids.size()));
        for(const auto id : ids) append(std::to_string(id));
        return payload;
    }

    std::string legacy_index_key(
        std::string_view scope,
        std::string_view kind
    ) {
        std::string key;
        const auto append = [&key](std::string_view value) {
            key += std::to_string(value.size());
            key.push_back(':');
            key.append(value.data(), value.size());
        };
        append(scope);
        append(kind);
        return key;
    }

    std::string serialize_legacy_envelope(
        const agent_memory::KnowledgeUnitEnvelope& envelope
    ) {
        std::string payload;
        const auto append = [&payload](std::string_view value) {
            payload += std::to_string(value.size());
            payload.push_back(':');
            payload.append(value.data(), value.size());
        };
        const auto append_uint = [&append](std::uint64_t value) {
            append(std::to_string(value));
        };
        const auto append_int = [&append](std::int64_t value) {
            append(std::to_string(value));
        };
        const auto append_bytes = [&append](const std::uint8_t* bytes, std::size_t size) {
            append(std::string_view{reinterpret_cast<const char*>(bytes), size});
        };
        append("agent_memory.knowledge_unit.v1");
        append_uint(envelope.id.value());
        append(agent_memory::to_string(envelope.kind));
        append(envelope.scope_id.value());
        append(envelope.primary_text);
        append(envelope.display_text);
        append("active");
        append_uint(envelope.sources.size());
        for(const auto& source : envelope.sources) {
            append(source.resource_id.value());
            append("revision_bound");
            append("1");
            append(source.resource_revision->resource_id.value());
            append_uint(source.resource_revision->generation);
            append("sha256");
            append_bytes(
                source.resource_revision->body_digest.bytes.data(),
                source.resource_revision->body_digest.bytes.size()
            );
            append(source.uri);
            append_uint(source.excerpt.offset);
            append_uint(source.excerpt.length);
            append_bytes(source.quote_hash.data(), source.quote_hash.size());
            std::ostringstream confidence;
            confidence.imbue(std::locale::classic());
            confidence << std::setprecision(std::numeric_limits<double>::max_digits10)
                       << source.confidence;
            append(confidence.str());
            append("original");
            append(source.observed_at_ms ? "1" : "0");
            if(source.observed_at_ms) append_uint(*source.observed_at_ms);
            append(source.preview);
        }
        append_int(envelope.created_at_ms);
        append_int(envelope.updated_at_ms);
        append_int(envelope.observed_at_ms);
        append_uint(envelope.revision);
        append_bytes(envelope.content_hash.bytes.data(), envelope.content_hash.bytes.size());
        append_uint(envelope.content_hash_recipe_version);
        std::ostringstream priority;
        priority.imbue(std::locale::classic());
        priority << std::setprecision(std::numeric_limits<double>::max_digits10)
                 << envelope.priority_weight;
        append(priority.str());
        append_uint(envelope.supersedes.size());
        for(const auto id : envelope.supersedes) append_uint(id.value());
        append(envelope.superseded_by ? "1" : "0");
        if(envelope.superseded_by) append_uint(envelope.superseded_by->value());
        append(envelope.derived_from ? "1" : "0");
        if(envelope.derived_from) append_uint(envelope.derived_from->value());
        return payload;
    }

    std::string legacy_content_key(const agent_memory::KnowledgeUnitEnvelope& envelope) {
        std::string key;
        const auto append = [&key](std::string_view value) {
            key += std::to_string(value.size());
            key.push_back(':');
            key.append(value.data(), value.size());
        };
        append(agent_memory::to_string(envelope.kind));
        append(envelope.scope_id.value());
        append(std::string_view{
            reinterpret_cast<const char*>(envelope.content_hash.bytes.data()),
            envelope.content_hash.bytes.size()
        });
        return key;
    }

void run_bounded_batch_checks() {
     using namespace agent_memory;
     const auto path = test_path();
     std::error_code error;
     std::filesystem::remove(path, error);

     {
     MdbxKnowledgeUnitStore store({path.string(), "agent_memory_batch", false});
     bool rejected_empty = false;
     try { (void)store.create_or_get_units({}); }
     catch(const std::invalid_argument&) { rejected_empty = true; }
     expect(rejected_empty, "empty knowledge-unit batch was accepted");
     std::vector<KnowledgeUnitCreateRequest> initial;
     initial.push_back(make_request("tenant-batch", 0x41, "batch-1"));
     initial.push_back(make_request("tenant-batch", 0x42, "batch-2"));
     initial.push_back(make_request("tenant-batch", 0x43, "batch-3"));
     const auto first_batch = store.create_or_get_units(std::move(initial));
     expect(first_batch.size() == 3, "batch must return one envelope per request");
     expect(first_batch[0].id.value() == 1 && first_batch[1].id.value() == 2 &&
                first_batch[2].id.value() == 3,
            "batch allocator must assign monotonic ids");
     expect(store.scan_by_scope_and_kind(
                ScopeId{"tenant-batch"}, KnowledgeUnitKind::Chunk
            ).size() == 3,
            "batch must publish every index entry");

     std::vector<KnowledgeUnitCreateRequest> deduplicated;
     deduplicated.push_back(make_request("tenant-batch", 0x42, "ignored"));
     deduplicated.push_back(make_request("tenant-batch", 0x44, "batch-4"));
     const auto replay_batch = store.create_or_get_units(std::move(deduplicated));
     expect(replay_batch.size() == 2 && replay_batch[0].id.value() == 2 &&
                replay_batch[0].display_text == "batch-2" &&
                replay_batch[1].id.value() == 4,
            "batch must preserve content-key deduplication and order");

     std::vector<KnowledgeUnitCreateRequest> invalid_batch;
     invalid_batch.push_back(make_request("tenant-batch", 0x45, "must rollback"));
     auto invalid_request = make_request("tenant-batch", 0x46, "invalid");
     invalid_request.sources.clear();
     invalid_batch.push_back(std::move(invalid_request));
     bool rejected_invalid_batch = false;
     try { (void)store.create_or_get_units(std::move(invalid_batch)); }
     catch(const std::invalid_argument&) { rejected_invalid_batch = true; }
     expect(rejected_invalid_batch, "invalid batch request was accepted");
     expect(!store.find_by_content_key(KnowledgeUnitKey{
                KnowledgeUnitKind::Chunk, ScopeId{"tenant-batch"},
                make_request("tenant-batch", 0x45, "must rollback").content_hash.value()
            }),
            "failed batch left a partial content-key mapping");
     const auto after_rollback = store.create_or_get_unit(
         make_request("tenant-batch", 0x47, "after rollback")
     );
     expect(after_rollback.id.value() == 5,
            "failed batch advanced the monotonic allocator");

     std::vector<KnowledgeUnitCreateRequest> intra_batch_duplicates;
     intra_batch_duplicates.push_back(make_request("tenant-batch", 0x48, "first"));
     intra_batch_duplicates.push_back(make_request("tenant-batch", 0x48, "ignored"));
     const auto intra_batch_result = store.create_or_get_units(
         std::move(intra_batch_duplicates)
     );
     expect(intra_batch_result.size() == 2 &&
                intra_batch_result[0].id == intra_batch_result[1].id &&
                intra_batch_result[0].display_text == "first",
            "identical content keys in one batch must deduplicate");
     expect(store.scan_by_scope_and_kind(
                ScopeId{"tenant-batch"}, KnowledgeUnitKind::Chunk
            ).size() == 6,
            "intra-batch deduplication must leave one index entry");

     std::vector<KnowledgeUnitCreateRequest> bounded;
     bounded.reserve(kMdbxKnowledgeUnitMaxBatchSize);
     for(std::size_t index = 0; index < kMdbxKnowledgeUnitMaxBatchSize; ++index) {
         bounded.push_back(make_request(
             "tenant-batch-same-scope",
             static_cast<std::uint8_t>(index),
             "bounded-" + std::to_string(index)
         ));
     }
     const auto bounded_result = store.create_or_get_units(std::move(bounded));
     expect(bounded_result.size() == kMdbxKnowledgeUnitMaxBatchSize,
            "maximum bounded batch size was not accepted");
     expect(store.scan_by_scope_and_kind(
                ScopeId{"tenant-batch-same-scope"}, KnowledgeUnitKind::Chunk
            ).size() == kMdbxKnowledgeUnitMaxBatchSize,
            "maximum batch must preserve one scope's by-kind order");
     auto oversized = make_request("tenant-oversized-0", 0xa0, "oversized");
     std::vector<KnowledgeUnitCreateRequest> oversized_batch;
     oversized_batch.resize(kMdbxKnowledgeUnitMaxBatchSize + 1, oversized);
     bool rejected_oversized = false;
     try { (void)store.create_or_get_units(std::move(oversized_batch)); }
     catch(const std::invalid_argument&) { rejected_oversized = true; }
     expect(rejected_oversized, "oversized knowledge-unit batch was accepted");
     }

     const auto guarded_path = test_path();
     std::filesystem::remove(guarded_path, error);
     auto context = MdbxStorageContext::open(guarded_path.string());
     {
         mdbxc::KeyValueTable<std::string, std::string> tokens(
             context->connection(), "agent_memory_resource_import_fencing_tokens"
         );
         tokens.insert_or_assign("resource:batch", "token-v1");
     }
     {
     MdbxKnowledgeUnitStoreOptions guarded_options;
     guarded_options.context = context;
     guarded_options.table_prefix = "agent_memory_batch_guarded";
     guarded_options.publication_token_guard_table_name =
         "agent_memory_resource_import_fencing_tokens";
     MdbxKnowledgeUnitStore guarded_store{std::move(guarded_options)};
     std::vector<KnowledgeUnitCreateRequest> guarded_requests;
     guarded_requests.push_back(make_request_for_source(
         "tenant-guarded", ResourceId{"resource:batch"}, 1, 0xb1, "guarded-1"
     ));
     guarded_requests.push_back(make_request_for_source(
         "tenant-guarded", ResourceId{"resource:batch"}, 2, 0xb2, "guarded-2"
     ));
     const auto guarded_result = guarded_store.create_or_get_units_guarded(
         std::move(guarded_requests),
         MdbxKnowledgeUnitPublicationGuard{
             "agent_memory_resource_import_fencing_tokens", "resource:batch", "token-v1"
         }
     );
     expect(guarded_result.size() == 2,
            "guarded batch did not publish all envelopes");
     {
         mdbxc::KeyValueTable<std::string, std::string> tokens(
             context->connection(), "agent_memory_resource_import_fencing_tokens"
         );
         auto txn = context->connection()->transaction(mdbxc::TransactionMode::WRITABLE);
         tokens.insert_or_assign("resource:batch", "token-v2", txn);
         txn.commit();
     }
     std::vector<KnowledgeUnitCreateRequest> stale_requests;
     stale_requests.push_back(make_request_for_source(
         "tenant-guarded", ResourceId{"resource:batch"}, 3, 0xb3, "stale-1"
     ));
     stale_requests.push_back(make_request_for_source(
         "tenant-guarded", ResourceId{"resource:batch"}, 4, 0xb4, "stale-2"
     ));
     bool rejected_stale = false;
     try {
         (void)guarded_store.create_or_get_units_guarded(
             std::move(stale_requests),
             MdbxKnowledgeUnitPublicationGuard{
                 "agent_memory_resource_import_fencing_tokens", "resource:batch", "token-v1"
             }
         );
     } catch(const std::runtime_error& error_value) {
         rejected_stale = std::string_view{error_value.what()}.find(
             "knowledge-unit publication fence rejected"
         ) != std::string_view::npos;
     }
     expect(rejected_stale, "guarded batch accepted a stale durable token");
     expect(guarded_store.scan_by_scope(ScopeId{"tenant-guarded"}).size() == 2,
            "stale guarded batch partially published envelopes");
     std::vector<KnowledgeUnitCreateRequest> cross_resource_requests;
     cross_resource_requests.push_back(make_request_for_source(
         "tenant-guarded", ResourceId{"resource:batch"}, 5, 0xb5, "cross-a"
     ));
     cross_resource_requests.push_back(make_request_for_source(
         "tenant-guarded", ResourceId{"resource:other"}, 1, 0xb6, "cross-b"
     ));
     bool rejected_cross_resource = false;
     try {
         (void)guarded_store.create_or_get_units_guarded(
             std::move(cross_resource_requests),
             MdbxKnowledgeUnitPublicationGuard{
                 "agent_memory_resource_import_fencing_tokens", "resource:batch", "token-v2"
             }
         );
     } catch(const std::invalid_argument& error_value) {
         rejected_cross_resource = std::string_view{error_value.what()}.find(
             "does not match the source resource"
         ) != std::string_view::npos;
     }
     expect(rejected_cross_resource,
            "guarded batch accepted a request for a different resource");
     expect(guarded_store.scan_by_scope(ScopeId{"tenant-guarded"}).size() == 2,
            "cross-resource guarded batch partially published envelopes");
     }
     context.reset();
     expect(std::filesystem::remove(guarded_path, error) ||
                !std::filesystem::exists(guarded_path),
            "guarded batch test database could not be removed");
     std::filesystem::remove(path, error);
 }

} // namespace

namespace {

void test_bounded_census() {
    using namespace agent_memory;
    constexpr auto chunk = KnowledgeUnitKind::Chunk;
    constexpr auto complete = MdbxCanonicalCensusStatus::Complete;
    constexpr auto budget = MdbxCanonicalCensusStatus::BudgetExceeded;
    const auto path = test_path();
    const auto foreign_path = path.string() + ".foreign";
    {
        const auto context = MdbxStorageContext::open(path.string());
        const auto other_context = MdbxStorageContext::open(foreign_path);
        MdbxKnowledgeUnitStoreOptions options;
        options.context = context;
        MdbxKnowledgeUnitStore store{options};
        const ScopeId scope{"census"};
        const auto a = store.create_or_get_unit(make_request("census", 1, "first"));
        const auto b = store.create_or_get_unit(make_request("census", 2, "second"));
        const auto other = store.create_or_get_unit(make_request("censut", 3, "other scope"));
        mdbxc::KeyValueTable<std::string, std::string> index{
            context->connection(), "agent_memory_knowledge_units_by_kind"};

        auto read = context->connection()->transaction(mdbxc::TransactionMode::READ_ONLY);
        auto initial = store.census_in_transaction(scope, chunk, read, {2, 4096});
        expect(initial.status == complete && initial.units.size() == 2 &&
               initial.index_rows_examined == 2 && initial.units[0].id == a.id &&
               initial.units[1].id == b.id && initial.bytes_examined > 0,
               "an exact-cap census must prove prefix exhaustion in index order");
        const auto empty = store.census_in_transaction(ScopeId{"empty"}, chunk, read, {0, 0});
        const auto wrong_kind = store.census_in_transaction(scope, KnowledgeUnitKind::Note, read, {0, 0});
        expect(empty.status == complete && empty.units.empty() && empty.index_rows_examined == 0 &&
               wrong_kind.status == complete && wrong_kind.units.empty(), "empty prefix must be complete");
        const auto zero = store.census_in_transaction(scope, chunk, read, {0, 0});
        const auto one = store.census_in_transaction(scope, chunk, read, {1, 4096});
        expect(zero.status == budget && zero.units.empty() && zero.index_rows_examined == 1 &&
               zero.bytes_examined == 0 && one.status == budget && one.units.empty() &&
               one.index_rows_examined == 2, "row cap requires a bounded N+1 proof, not successful empty");
        const auto exact_bytes = store.census_in_transaction(scope, chunk, read, {2, initial.bytes_examined});
        const auto short_bytes = store.census_in_transaction(scope, chunk, read, {2, initial.bytes_examined - 1});
        expect(exact_bytes.status == complete && short_bytes.status == budget && short_bytes.units.empty() &&
               short_bytes.bytes_examined < initial.bytes_examined,
               "byte budget must bound index and envelope work without returning a prefix");

        const auto primary = store.primary_census_in_transaction(scope, chunk, read, {32, 4096});
        expect(primary.status == complete && primary.units.size() == 2 &&
               primary.units[0].id == a.id && primary.units[1].id == b.id &&
               primary.index_rows_examined == 0 && primary.primary_rows_examined > 3,
               "primary census must filter results but charge off-scope and bookkeeping rows");
        const auto primary_exact = store.primary_census_in_transaction(scope, chunk, read,
            {primary.primary_rows_examined, primary.bytes_examined});
        const auto primary_n_plus_one = store.primary_census_in_transaction(scope, chunk, read,
            {primary.primary_rows_examined - 1, primary.bytes_examined});
        const auto primary_byte_short = store.primary_census_in_transaction(scope, chunk, read,
            {primary.primary_rows_examined, primary.bytes_examined - 1});
        expect(primary_exact.status == complete && primary_exact.units.size() == 2 &&
               primary_n_plus_one.status == budget && primary_n_plus_one.units.empty() &&
               primary_n_plus_one.primary_rows_examined == primary.primary_rows_examined &&
               primary_byte_short.status == budget && primary_byte_short.units.empty(),
               "primary row and byte caps must refuse without partial evidence");

        std::exception_ptr writer_failure;
        std::thread writer([&] {
            try {
                KnowledgeUnitMutablePatch patch;
                patch.display_text = "changed";
                patch.lifecycle_state = KnowledgeUnitLifecycleState::Deprecated;
                static_cast<void>(store.update_mutable_fields(a.id, patch));
                expect(store.erase(b.id), "test writer did not erase the second unit");
            } catch(...) {
                writer_failure = std::current_exception();
            }
        });
        writer.join();
        if(writer_failure) std::rethrow_exception(writer_failure);
        const auto pinned = store.census_in_transaction(scope, chunk, read);
        const auto point = store.find_in_transaction(a.id, read);
        expect(pinned.status == complete && pinned.units.size() == 2 && point &&
               pinned.units[0].revision == point->revision && point->revision == a.revision &&
               store.find_in_transaction(b.id, read).has_value(), "census and point read must share the old snapshot");
        read.commit();
        expect(initial.units[0].display_text == "first", "owned evidence must survive transaction close");
        const auto validate_rejected = [&](const mdbxc::Transaction& invalid) {
            bool rejected = false;
            try { static_cast<void>(store.census_in_transaction(scope, chunk, invalid)); }
            catch(const std::invalid_argument&) { rejected = true; }
            expect(rejected, "census accepted an invalid read transaction");
        };
        validate_rejected(read);
        auto foreign = other_context->connection()->transaction(mdbxc::TransactionMode::READ_ONLY);
        validate_rejected(foreign);
        foreign.commit();
        auto writable = context->connection()->transaction(mdbxc::TransactionMode::WRITABLE);
        validate_rejected(writable);
        writable.rollback();

        read.begin();
        const auto fresh = store.census_in_transaction(scope, chunk, read);
        expect(fresh.status == complete && fresh.units.size() == 1 && fresh.units[0].id == a.id &&
               fresh.units[0].lifecycle_state == KnowledgeUnitLifecycleState::Deprecated &&
               fresh.units[0].revision > a.revision && !store.find_in_transaction(b.id, read),
               "new snapshot must see erase and revision and must not hide non-active entries");
        read.commit();

        const auto legacy = ScopeId{"legacy-census"};
        index.insert_or_assign(legacy_index_key(legacy.value(), "chunk"), encode_legacy_index({1, 2}));
        read.begin();
        const auto packed = store.census_in_transaction(legacy, chunk, read, {1, 1});
        expect(packed.status == MdbxCanonicalCensusStatus::UnsupportedLayout && packed.units.empty() &&
               packed.index_rows_examined == 1 && packed.bytes_examined == 0,
               "packed legacy rows must refuse without decoding or copying their values");
        read.commit();

        index.insert_or_assign(legacy_index_key(scope.value(), "chunk") + std::string(8, '\x7f'),
                               std::to_string(other.id.value()));
        read.begin();
        const auto capped = store.census_in_transaction(scope, chunk, read, {1, 4096});
        expect(capped.status == budget && capped.index_rows_examined == 2 && capped.units.empty(),
               "N+1 proof must not decode that row's foreign envelope");
        bool mismatch = false;
        try { static_cast<void>(store.census_in_transaction(scope, chunk, read)); }
        catch(const MdbxPersistedMetadataError&) { mismatch = true; }
        expect(mismatch, "fully visited index row must match its canonical scope");
        read.commit();

        mdbxc::KeyValueTable<std::string, std::string> raw_envelopes{
            context->connection(), "agent_memory_knowledge_units"};
        raw_envelopes.insert_or_assign(std::to_string(a.id.value()), std::string(8192, 'x'));
        read.begin();
        const auto oversized = store.census_in_transaction(scope, chunk, read, {1, 4096});
        expect(oversized.status == budget && oversized.units.empty() &&
               oversized.index_rows_examined == 1 && oversized.bytes_examined <= 4096,
               "an over-budget malformed envelope must not reach its decoder");
        const auto primary_oversized = store.primary_census_in_transaction(
            ScopeId{"empty"}, chunk, read, {32, 4096});
        expect(primary_oversized.status == budget && primary_oversized.units.empty(),
               "an off-scope primary row must still consume the byte budget before decode");
        bool invalid_primary = false;
        try {
            static_cast<void>(store.primary_census_in_transaction(
                ScopeId{"empty"}, chunk, read, {32, 16384}));
        } catch(const MdbxPersistedMetadataError&) {
            invalid_primary = true;
        }
        expect(invalid_primary, "malformed admitted primary data must not prove an empty population");
        read.commit();
    }
    std::error_code error;
    std::filesystem::remove(path, error);
    std::filesystem::remove(path.string() + "-lck", error);
    std::filesystem::remove(foreign_path, error);
    std::filesystem::remove(foreign_path + "-lck", error);
}

} // namespace

int main() {
    test_bounded_census();
     run_bounded_batch_checks();
    {
        const auto legacy_path = test_path();
        std::error_code legacy_error;
        std::filesystem::remove(legacy_path, legacy_error);
        const auto legacy_first = make_envelope(
            "legacy-scope", 0x51, 10, "legacy first"
        );
        const auto legacy_second = make_envelope(
            "legacy-scope", 0x52, 100, "legacy second"
        );
        {
            auto context = agent_memory::MdbxStorageContext::open(
                legacy_path.string(), false, agent_memory::kDefaultMdbxMaxDbs
            );
            mdbxc::KeyValueTable<std::string, std::string> legacy_units(
                context->connection(), "agent_memory_legacy_knowledge_units"
            );
            mdbxc::KeyValueTable<std::string, std::string> legacy_content_keys(
                context->connection(), "agent_memory_legacy_content_key_to_unit_id"
            );
            mdbxc::KeyValueTable<std::string, std::string> legacy_index(
                context->connection(), "agent_memory_legacy_knowledge_units_by_kind"
            );
            legacy_units.insert_or_assign(
                std::to_string(legacy_first.id.value()),
                serialize_legacy_envelope(legacy_first)
            );
            legacy_units.insert_or_assign(
                std::to_string(legacy_second.id.value()),
                serialize_legacy_envelope(legacy_second)
            );
            legacy_units.insert_or_assign("@next_id", "101");
            legacy_content_keys.insert_or_assign(
                legacy_content_key(legacy_first), std::to_string(legacy_first.id.value())
            );
            legacy_content_keys.insert_or_assign(
                legacy_content_key(legacy_second), std::to_string(legacy_second.id.value())
            );
            legacy_index.insert_or_assign(
                legacy_index_key("legacy-scope", "chunk"),
                encode_legacy_index({10, 100})
            );
        }
        {
        agent_memory::MdbxKnowledgeUnitStore migrated({
            legacy_path.string(), "agent_memory_legacy", false
        });
        expect(migrated.scan_by_scope_and_kind(
                   agent_memory::ScopeId{"legacy-scope"},
                   agent_memory::KnowledgeUnitKind::Chunk
               ) == std::vector<agent_memory::KnowledgeUnitId>{
                   agent_memory::KnowledgeUnitId{10},
                   agent_memory::KnowledgeUnitId{100}
               }, "legacy serialized index must remain readable");
        const auto restored_first = migrated.find(legacy_first.id);
        expect(restored_first && restored_first->primary_text == legacy_first.primary_text,
               "legacy envelope must deserialize from the real fixture");
        const auto restored_key = migrated.find_by_content_key({
            legacy_first.kind, legacy_first.scope_id, legacy_first.content_hash
        });
        expect(restored_key && *restored_key == legacy_first.id,
               "legacy content-key mapping must survive upgrade");
        const auto duplicate = migrated.create_or_get_unit(
            make_request("legacy-scope", 0x51, "duplicate legacy")
        );
        expect(duplicate.id == legacy_first.id,
               "legacy content-key deduplication must return the original id");
        expect(migrated.scan_by_scope_and_kind(
                   agent_memory::ScopeId{"legacy-scope"},
                   agent_memory::KnowledgeUnitKind::Chunk
               ) == std::vector<agent_memory::KnowledgeUnitId>{
                   agent_memory::KnowledgeUnitId{10},
                   agent_memory::KnowledgeUnitId{100}
               }, "legacy deduplication must not append a duplicate index entry");
        const auto migrated_unit = migrated.create_or_get_unit(
            make_request("legacy-scope", 0x53, "migrated")
        );
        expect(migrated_unit.id.value() == 101,
               "legacy allocator frontier must be preserved during migration");
        expect(migrated.scan_by_scope_and_kind(
                   agent_memory::ScopeId{"legacy-scope"},
                   agent_memory::KnowledgeUnitKind::Chunk
               ) == std::vector<agent_memory::KnowledgeUnitId>{
                   agent_memory::KnowledgeUnitId{10},
                   agent_memory::KnowledgeUnitId{100},
                   agent_memory::KnowledgeUnitId{101}
               }, "legacy index must migrate before appending new entries");
        expect(migrated.erase(migrated_unit.id),
               "migrated index entry must be erasable");
        expect(migrated.scan_by_scope_and_kind(
                   agent_memory::ScopeId{"legacy-scope"},
                   agent_memory::KnowledgeUnitKind::Chunk
               ) == std::vector<agent_memory::KnowledgeUnitId>{
                   agent_memory::KnowledgeUnitId{10},
                   agent_memory::KnowledgeUnitId{100}
               }, "migrated index erase must preserve remaining order");
        }
        {
            auto context = agent_memory::MdbxStorageContext::open(
                legacy_path.string(), false, agent_memory::kDefaultMdbxMaxDbs
            );
            mdbxc::KeyValueTable<std::string, std::string> untouched_index(
                context->connection(), "agent_memory_legacy_knowledge_units_by_kind"
            );
            untouched_index.insert_or_assign(
                legacy_index_key("untouched-scope", "chunk"),
                encode_legacy_index({10})
            );
        }
        {
            agent_memory::MdbxKnowledgeUnitStore v2_reader({
                legacy_path.string(), "agent_memory_legacy", false
            });
            expect(v2_reader.scan_by_scope_and_kind(
                       agent_memory::ScopeId{"untouched-scope"},
                       agent_memory::KnowledgeUnitKind::Chunk
                   ) == std::vector<agent_memory::KnowledgeUnitId>{
                       agent_memory::KnowledgeUnitId{10}
                   }, "untouched legacy group must remain readable after v2 activation");
        }
        const auto rollback_path = test_path();
        {
            auto context = agent_memory::MdbxStorageContext::open(
                rollback_path.string(), false, agent_memory::kDefaultMdbxMaxDbs
            );
            mdbxc::KeyValueTable<std::string, std::string> units(
                context->connection(), "agent_memory_rollback_knowledge_units"
            );
            mdbxc::KeyValueTable<std::string, std::string> index(
                context->connection(), "agent_memory_rollback_knowledge_units_by_kind"
            );
            index.insert_or_assign(
                legacy_index_key("rollback-scope", "chunk"),
                encode_legacy_index({10})
            );
            auto txn = context->connection()->transaction(mdbxc::TransactionMode::WRITABLE);
            index.erase(legacy_index_key("rollback-scope", "chunk"), txn);
            index.insert_or_assign(
                legacy_index_key("rollback-scope", "chunk") + std::string(8, '\0'),
                "10",
                txn
            );
            units.insert_or_assign("@knowledge_units_by_kind_schema_version", "2", txn);
        }
        {
            agent_memory::MdbxKnowledgeUnitStore rollback_check({
                rollback_path.string(), "agent_memory_rollback", false
            });
            expect(rollback_check.scan_by_scope_and_kind(
                       agent_memory::ScopeId{"rollback-scope"},
                       agent_memory::KnowledgeUnitKind::Chunk
                   ) == std::vector<agent_memory::KnowledgeUnitId>{
                       agent_memory::KnowledgeUnitId{10}
                   }, "aborted index migration must leave the legacy index intact");
        }
        std::filesystem::remove(rollback_path, legacy_error);
        {
            auto context = agent_memory::MdbxStorageContext::open(
                legacy_path.string(), false, agent_memory::kDefaultMdbxMaxDbs
            );
            mdbxc::KeyValueTable<std::string, std::string> mixed_index(
                context->connection(), "agent_memory_legacy_knowledge_units_by_kind"
            );
            mixed_index.insert_or_assign(
                legacy_index_key("legacy-scope", "chunk"),
                encode_legacy_index({10})
            );
        }
        {
            agent_memory::MdbxKnowledgeUnitStore mixed_check({
                legacy_path.string(), "agent_memory_legacy", false
            });
            bool rejected_mixed_format = false;
            try {
                (void)mixed_check.scan_by_scope_and_kind(
                    agent_memory::ScopeId{"legacy-scope"},
                    agent_memory::KnowledgeUnitKind::Chunk
                );
            } catch(const std::runtime_error&) {
                rejected_mixed_format = true;
            }
            expect(rejected_mixed_format,
                   "v2 marker with a legacy key must fail closed");
        }
        {
            auto context = agent_memory::MdbxStorageContext::open(
                legacy_path.string(), false, agent_memory::kDefaultMdbxMaxDbs
            );
            mdbxc::KeyValueTable<std::string, std::string> mixed_index(
                context->connection(), "agent_memory_legacy_knowledge_units_by_kind"
            );
            mixed_index.erase(legacy_index_key("legacy-scope", "chunk"));
        }
        std::filesystem::remove(legacy_path, legacy_error);
    }

    const auto path = test_path();
    std::error_code error;
    {
        const auto snapshot_path = test_path();
        std::error_code snapshot_error;
        std::filesystem::remove(snapshot_path, snapshot_error);
        {
            auto context = agent_memory::MdbxStorageContext::open(
                snapshot_path.string(), false, agent_memory::kDefaultMdbxMaxDbs
            );
            mdbxc::KeyValueTable<std::string, std::string> units(
                context->connection(), "agent_memory_snapshot_knowledge_units"
            );
            mdbxc::KeyValueTable<std::string, std::string> index(
                context->connection(), "agent_memory_snapshot_knowledge_units_by_kind"
            );
            units.insert_or_assign("@knowledge_units_by_kind_schema_version", "1");
            index.insert_or_assign(
                legacy_index_key("snapshot-scope", "chunk"),
                encode_legacy_index({10})
            );
        }
        {
        auto reader_context = agent_memory::MdbxStorageContext::open(
            snapshot_path.string(), false, agent_memory::kDefaultMdbxMaxDbs
        );
        mdbxc::KeyValueTable<std::string, std::string> reader_units(
            reader_context->connection(), "agent_memory_snapshot_knowledge_units"
        );
        mdbxc::KeyValueTable<std::string, std::string> reader_index(
            reader_context->connection(), "agent_memory_snapshot_knowledge_units_by_kind"
        );
        const auto reader_txn = reader_context->connection()->transaction(
            mdbxc::TransactionMode::READ_ONLY
        );
        const auto marker_before = reader_units.find(
            "@knowledge_units_by_kind_schema_version", reader_txn
        );
        {
            std::thread writer([&reader_context] {
                mdbxc::KeyValueTable<std::string, std::string> writer_units(
                    reader_context->connection(), "agent_memory_snapshot_knowledge_units"
                );
                mdbxc::KeyValueTable<std::string, std::string> writer_index(
                    reader_context->connection(),
                    "agent_memory_snapshot_knowledge_units_by_kind"
                );
                auto writer_txn = reader_context->connection()->transaction(
                    mdbxc::TransactionMode::WRITABLE
                );
                writer_index.erase(
                    legacy_index_key("snapshot-scope", "chunk"), writer_txn
                );
                writer_index.insert_or_assign(
                    legacy_index_key("snapshot-scope", "chunk") + std::string(8, '\0'),
                    "10",
                    writer_txn
                );
                writer_units.insert_or_assign(
                    "@knowledge_units_by_kind_schema_version", "2", writer_txn
                );
                writer_txn.commit();
            });
            writer.join();
        }
        const auto marker_after = reader_units.find(
            "@knowledge_units_by_kind_schema_version", reader_txn
        );
        const auto snapshot_entries = reader_index.range<std::vector>(
            legacy_index_key("snapshot-scope", "chunk"),
            legacy_index_key("snapshot-scope", "chunk") + std::string(8, '\xff'),
            reader_txn
        );
        expect(marker_before && marker_after && *marker_before == "1" &&
                   *marker_after == "1",
               "read-only snapshot must keep the schema marker stable");
        expect(snapshot_entries.size() == 1 && snapshot_entries.front().first ==
                   legacy_index_key("snapshot-scope", "chunk"),
               "read-only snapshot must keep the legacy index view stable");
        reader_context.reset();
        }
        std::filesystem::remove(snapshot_path, snapshot_error);
    }

    std::filesystem::remove(path, error);

    agent_memory::KnowledgeUnitId first_id;
    {
        agent_memory::MdbxKnowledgeUnitStore store({
            path.string(), "agent_memory_test", false
        });

        auto first_request = make_request("tenant-a", 0x01, "first display");
        const auto key_hash = *first_request.content_hash;
        const auto first = store.create_or_get_unit(std::move(first_request));
        first_id = first.id;
        expect(first_id.value() == 1, "first knowledge-unit id must start at one");
        expect(first.revision == 1, "new knowledge unit must start at revision one");
        expect(first.sources.size() == 1, "source summary must be persisted inline");
        expect(first.sources.front().resource_revision->generation == 7,
               "source revision generation must be retained");

        auto duplicate_request = make_request("tenant-a", 0x01, "ignored duplicate");
        const auto duplicate = store.create_or_get_unit(std::move(duplicate_request));
        expect(duplicate.id == first.id, "same content key must deduplicate");
        expect(duplicate.display_text == "first display",
               "dedupe must not overwrite the existing envelope");

        auto no_assertion_request = make_request(
            "tenant-no-assertion", 0x02, "storage computes the hash"
        );
        no_assertion_request.content_hash.reset();
        const auto no_assertion_unit = store.create_or_get_unit(
            std::move(no_assertion_request)
        );
        expect(
            no_assertion_unit.content_hash
                == agent_memory::compute_chunk_content_hash(
                    no_assertion_unit.scope_id,
                    no_assertion_unit.primary_text,
                    no_assertion_unit.sources,
                    no_assertion_unit.content_hash_recipe_version
                ),
            "M0 storage must compute content hash without a caller assertion"
        );

        auto bad_assertion_request = make_request(
            "tenant-bad-assertion", 0x03, "rejected hash assertion"
        );
        bad_assertion_request.content_hash = agent_memory::ContentHash{};
        bool rejected_bad_assertion = false;
        try { (void)store.create_or_get_unit(std::move(bad_assertion_request)); }
        catch(const std::invalid_argument&) { rejected_bad_assertion = true; }
        expect(rejected_bad_assertion,
               "M0 must reject a mismatched optional content hash assertion");

        auto legacy_request = make_request("tenant-legacy", 0x70, "legacy preview");
        legacy_request.sources.front().reference_mode =
            agent_memory::SourceReferenceMode::LegacyPreviewOnly;
        legacy_request.sources.front().resource_revision.reset();
        legacy_request.sources.front().excerpt = agent_memory::TextRange{};
        legacy_request.sources.front().quote_hash = {};
        legacy_request.content_hash = agent_memory::compute_chunk_content_hash(
            legacy_request.scope_id,
            legacy_request.primary_text,
            legacy_request.sources,
            legacy_request.content_hash_recipe_version
        );
        bool rejected_legacy_create = false;
        try { (void)store.create_or_get_unit(std::move(legacy_request)); }
        catch(const std::invalid_argument&) { rejected_legacy_create = true; }
        expect(rejected_legacy_create,
               "M0 create must reject legacy preview-only Chunk provenance");

        auto legacy_envelope = make_envelope(
            "tenant-legacy-upsert", 0x71, 900, "legacy preview upsert"
        );
        legacy_envelope.sources.front().reference_mode =
            agent_memory::SourceReferenceMode::LegacyPreviewOnly;
        legacy_envelope.sources.front().resource_revision.reset();
        legacy_envelope.sources.front().excerpt = agent_memory::TextRange{};
        legacy_envelope.sources.front().quote_hash = {};
        legacy_envelope.content_hash = agent_memory::compute_chunk_content_hash(
            legacy_envelope.scope_id,
            legacy_envelope.primary_text,
            legacy_envelope.sources,
            legacy_envelope.content_hash_recipe_version
        );
        bool rejected_legacy_upsert = false;
        try { store.upsert(std::move(legacy_envelope)); }
        catch(const std::invalid_argument&) { rejected_legacy_upsert = true; }
        expect(rejected_legacy_upsert,
               "M0 upsert must reject legacy preview-only Chunk provenance");

        auto same_bytes_other_resource = make_request_for_source(
            "tenant-a",
            agent_memory::ResourceId{"resource:other"},
            7,
            0x01,
            "same bytes, other resource"
        );
        const auto other_resource_unit = store.create_or_get_unit(
            std::move(same_bytes_other_resource)
        );
        expect(other_resource_unit.id != first.id,
               "equal body bytes from different resources must not deduplicate");
        expect(other_resource_unit.sources.front().resource_id ==
                   agent_memory::ResourceId{"resource:other"},
               "deduplicated identity must retain the other resource provenance");

        auto same_resource_next_generation = make_request_for_source(
            "tenant-a",
            agent_memory::ResourceId{"resource:manual"},
            8,
            0x01,
            "same bytes, next generation"
        );
        const auto next_generation_unit = store.create_or_get_unit(
            std::move(same_resource_next_generation)
        );
        expect(next_generation_unit.id != first.id,
               "different resource generations must not deduplicate");
        expect(next_generation_unit.sources.front().resource_revision->generation == 8,
               "generation-specific identity must retain its provenance revision");

        auto mismatched_identity = make_request("tenant-a", 0x01, "different");
        mismatched_identity.primary_text = "different canonical text";
        mismatched_identity.content_hash = duplicate.content_hash;
        bool rejected_mismatched_identity = false;
        try { (void)store.create_or_get_unit(std::move(mismatched_identity)); }
        catch(const std::invalid_argument&) { rejected_mismatched_identity = true; }
        expect(rejected_mismatched_identity,
               "caller hash assertion must not hide a different Chunk identity");

        const auto key = agent_memory::KnowledgeUnitKey{
            agent_memory::KnowledgeUnitKind::Chunk,
            agent_memory::ScopeId{"tenant-a"},
            key_hash
        };
        const auto by_key = store.find_by_content_key(key);
        expect(by_key && *by_key == first.id, "content-key lookup must return the unit id");

        const auto updated = store.update_mutable_fields(
            first.id,
            agent_memory::KnowledgeUnitMutablePatch{
                std::string{"updated display"},
                std::nullopt,
                std::nullopt,
                std::int64_t{140},
                std::nullopt
            }
        );
        expect(updated.id == first.id, "mutable update must preserve unit id");
        expect(updated.revision == 2, "mutable update must advance envelope revision");
        expect(updated.display_text == "updated display",
               "mutable display field must be persisted");

        const auto priority_only = store.update_mutable_fields(
            first.id,
            agent_memory::KnowledgeUnitMutablePatch{
                std::nullopt, std::nullopt, std::nullopt, std::nullopt, 0.7
            }
        );
        expect(priority_only.revision == updated.revision,
               "priority-only patch must not advance envelope revision");

        auto non_identity_source = make_source(
            agent_memory::ResourceId{"resource:manual"},
            7,
            0x01
        );
        non_identity_source.uri = "https://example.test/source#updated";
        non_identity_source.preview = "updated durable source preview";
        non_identity_source.quote_hash = agent_memory::compute_quote_hash(
            non_identity_source.preview
        );
        const auto source_updated = store.update_mutable_fields(
            first.id,
            agent_memory::KnowledgeUnitMutablePatch{
                std::nullopt,
                std::vector<agent_memory::SourceRefSummary>{non_identity_source},
                std::nullopt,
                std::int64_t{160},
                std::nullopt
            }
        );
        expect(source_updated.revision == 3,
               "source summary update must advance envelope revision");
        expect(source_updated.sources.front().uri == "https://example.test/source#updated",
               "non-identity source summary update must be persisted");

        bool rejected_identity_source_update = false;
        auto changed_identity_source = make_source(
            agent_memory::ResourceId{"resource:manual"},
            8,
            0x20
        );
        try {
            (void)store.update_mutable_fields(
                first.id,
                agent_memory::KnowledgeUnitMutablePatch{
                    std::nullopt,
                    std::vector<agent_memory::SourceRefSummary>{changed_identity_source},
                    std::nullopt,
                    std::nullopt,
                    std::nullopt
                }
            );
        } catch(const std::invalid_argument&) {
            rejected_identity_source_update = true;
        }
        expect(rejected_identity_source_update,
               "source revision changes must not mutate Chunk identity in place");

        const auto lifecycle_unit = store.create_or_get_unit(
            make_request("tenant-lifecycle", 0x72, "lifecycle replay")
        );
        const auto deprecated_lifecycle_unit = store.update_mutable_fields(
            lifecycle_unit.id,
            agent_memory::KnowledgeUnitMutablePatch{
                std::nullopt,
                std::nullopt,
                agent_memory::KnowledgeUnitLifecycleState::Deprecated,
                std::nullopt,
                std::nullopt
            }
        );
        store.upsert(deprecated_lifecycle_unit);

        const auto combined_patch_unit = store.create_or_get_unit(
            make_request("tenant-combined-patch", 0x73, "combined patch")
        );
        const auto combined_patch_result = store.update_mutable_fields(
            combined_patch_unit.id,
            agent_memory::KnowledgeUnitMutablePatch{
                std::string{"combined display"},
                combined_patch_unit.sources,
                std::nullopt,
                std::nullopt,
                std::nullopt
            }
        );
        expect(combined_patch_result.revision == combined_patch_unit.revision + 1,
               "combined display and unchanged sources must advance revision once");

        bool rejected_invalid_quote_hash = false;
        auto invalid_quote_request = make_request("tenant-a", 0x55, "invalid quote");
        invalid_quote_request.sources.front().quote_hash[0] = static_cast<std::uint8_t>(
            invalid_quote_request.sources.front().quote_hash[0] ^ 0xffU
        );
        invalid_quote_request.content_hash = agent_memory::compute_chunk_content_hash(
            invalid_quote_request.scope_id,
            invalid_quote_request.primary_text,
            invalid_quote_request.sources,
            invalid_quote_request.content_hash_recipe_version
        );
        try { (void)store.create_or_get_unit(std::move(invalid_quote_request)); }
        catch(const std::invalid_argument&) { rejected_invalid_quote_hash = true; }
        expect(rejected_invalid_quote_hash,
               "create must reject a source summary with a stale quote hash");

        bool rejected_overlong_primary_text = false;
        auto overlong_request = make_request("tenant-a", 0x66, "overlong");
        overlong_request.primary_text.assign(1025, 'x');
        overlong_request.content_hash = agent_memory::compute_chunk_content_hash(
            overlong_request.scope_id,
            overlong_request.primary_text,
            overlong_request.sources,
            overlong_request.content_hash_recipe_version
        );
        try { (void)store.create_or_get_unit(std::move(overlong_request)); }
        catch(const std::invalid_argument&) { rejected_overlong_primary_text = true; }
        expect(rejected_overlong_primary_text,
               "create must reject primary text beyond the bounded M0 seed");

        bool rejected_multi_source = false;
        auto multi_source_request = make_request("tenant-a", 0x33, "multi-source");
        multi_source_request.sources.push_back(make_source(
            agent_memory::ResourceId{"resource:second"},
            1,
            0x44
        ));
        multi_source_request.content_hash = agent_memory::compute_chunk_content_hash(
            multi_source_request.scope_id,
            multi_source_request.primary_text,
            multi_source_request.sources,
            multi_source_request.content_hash_recipe_version
        );
        try { (void)store.create_or_get_unit(std::move(multi_source_request)); }
        catch(const std::invalid_argument&) { rejected_multi_source = true; }
        expect(rejected_multi_source,
               "M0 must reject multi-source Chunk identity until canonical hydration exists");

        bool rejected_empty_sources = false;
        try {
            (void)store.update_mutable_fields(
                first.id,
                agent_memory::KnowledgeUnitMutablePatch{
                    std::nullopt,
                    std::vector<agent_memory::SourceRefSummary>{},
                    std::nullopt,
                    std::nullopt,
                    std::nullopt
                }
            );
        } catch(const std::invalid_argument&) {
            rejected_empty_sources = true;
        }
        expect(rejected_empty_sources,
               "chunk update must reject removal of its required source summary");

        const auto other_scope = store.create_or_get_unit(
            make_request("tenant-b", 0x01, "other scope")
        );
        expect(other_scope.id != first.id,
               "the same content hash in another scope must not deduplicate");
        expect(store.scan_by_scope_and_kind(
                   agent_memory::ScopeId{"tenant-a"},
                   agent_memory::KnowledgeUnitKind::Chunk).size() == 3,
               "kind scan must remain scope-aware");
        expect(store.scan_by_scope_and_kind(
                   agent_memory::ScopeId{"tenant-b"},
                   agent_memory::KnowledgeUnitKind::Chunk).size() == 1,
               "kind scan must find only the requested scope");
        expect(store.scan_by_scope(agent_memory::ScopeId{"tenant-a"}).size() == 3,
               "scope index must not leak another tenant's unit");

        store.upsert(source_updated); // exact replay is accepted
        const auto upserted = store.find(first.id);
        expect(upserted && upserted->revision == source_updated.revision,
               "upsert must preserve a valid immutable identity");
        auto revision_rollback = source_updated;
        revision_rollback.revision = 1;
        bool rejected_revision_rollback = false;
        try { store.upsert(revision_rollback); } catch(const std::invalid_argument&) {
            rejected_revision_rollback = true;
        }
        expect(rejected_revision_rollback, "upsert must reject revision rollback");
        auto mutable_upsert = source_updated;
        mutable_upsert.display_text = "mutable through upsert";
        bool rejected_mutable_upsert = false;
        try { store.upsert(mutable_upsert); } catch(const std::invalid_argument&) {
            rejected_mutable_upsert = true;
        }
        expect(rejected_mutable_upsert, "upsert must reject mutable changes");
        auto recipe_mutation = source_updated;
        recipe_mutation.content_hash_recipe_version = 1;
        bool rejected_recipe_mutation = false;
        try { store.upsert(recipe_mutation); } catch(const std::invalid_argument&) {
            rejected_recipe_mutation = true;
        }
        expect(rejected_recipe_mutation, "upsert must reject recipe mutation");
        auto lifecycle_revival = source_updated;
        lifecycle_revival.lifecycle_state = agent_memory::KnowledgeUnitLifecycleState::Deprecated;
        bool rejected_lifecycle_revival = false;
        try { store.upsert(lifecycle_revival); } catch(const std::invalid_argument&) {
            rejected_lifecycle_revival = true;
        }
        expect(rejected_lifecycle_revival, "upsert must reject lifecycle mutation");
        auto created_mutation = source_updated;
        created_mutation.created_at_ms += 1;
        bool rejected_created_mutation = false;
        try { store.upsert(created_mutation); } catch(const std::invalid_argument&) {
            rejected_created_mutation = true;
        }
        expect(rejected_created_mutation, "upsert must reject created-at mutation");
        auto identity_mutation = source_updated;
        identity_mutation.primary_text = "identity mutation";
        bool rejected_identity_mutation = false;
        try {
            store.upsert(std::move(identity_mutation));
        } catch(const std::invalid_argument&) {
            rejected_identity_mutation = true;
        }
        expect(rejected_identity_mutation,
               "upsert must reject primary-text identity mutation");
        expect(store.erase(other_scope.id), "erase must remove an existing unit");
        expect(!store.find(other_scope.id), "erased unit must not remain readable");
        bool rejected_id_reuse = false;
        try {
            store.upsert(other_scope);
        } catch(const std::invalid_argument&) {
            rejected_id_reuse = true;
        }
        expect(rejected_id_reuse, "erased knowledge-unit ids must never be reused");

        const auto ordered_10 = make_envelope("tenant-order", 0x10, 10, "ten");
        const auto ordered_100 = make_envelope("tenant-order", 0x20, 100, "one hundred");
        const auto ordered_50 = make_envelope("tenant-order", 0x30, 50, "fifty");
        store.upsert(ordered_10);
        store.upsert(ordered_100);
        store.upsert(ordered_50);
        expect(store.scan_by_scope_and_kind(
                   agent_memory::ScopeId{"tenant-order"},
                   agent_memory::KnowledgeUnitKind::Chunk
               ) == std::vector<agent_memory::KnowledgeUnitId>{
                   agent_memory::KnowledgeUnitId{10},
                   agent_memory::KnowledgeUnitId{100},
                   agent_memory::KnowledgeUnitId{50}
               }, "kind scan must preserve insertion order, not numeric order");
        store.upsert(ordered_50);
        expect(store.scan_by_scope_and_kind(
                   agent_memory::ScopeId{"tenant-order"},
                   agent_memory::KnowledgeUnitKind::Chunk
               ).back().value() == 50,
               "exact replay must not reorder an existing index entry");
        expect(store.erase(agent_memory::KnowledgeUnitId{100}),
               "ordered unit must be erasable");
        expect(store.scan_by_scope_and_kind(
                   agent_memory::ScopeId{"tenant-order"},
                   agent_memory::KnowledgeUnitKind::Chunk
               ) == std::vector<agent_memory::KnowledgeUnitId>{
                   agent_memory::KnowledgeUnitId{10},
                   agent_memory::KnowledgeUnitId{50}
               }, "erase must remove only the erased index member");
        bool rejected_ordered_reinsert = false;
        try { store.upsert(ordered_100); }
        catch(const std::invalid_argument&) { rejected_ordered_reinsert = true; }
        expect(rejected_ordered_reinsert,
               "an erased explicit id must remain permanently reserved");

        bool rejected_conflicting_explicit_id = false;
        auto conflicting_id = ordered_10;
        conflicting_id.id = agent_memory::KnowledgeUnitId{102};
        try { store.upsert(conflicting_id); }
        catch(const std::invalid_argument&) { rejected_conflicting_explicit_id = true; }
        expect(rejected_conflicting_explicit_id,
               "conflicting content-key upsert must fail before mutating allocator state");
        expect(!store.find(agent_memory::KnowledgeUnitId{102}),
               "failed explicit upsert must leave no partial envelope row");
    }

    {
        agent_memory::MdbxKnowledgeUnitStore reopened({
            path.string(), "agent_memory_test", false
        });
        const auto restored = reopened.find(first_id);
        expect(restored && restored->display_text == "updated display",
               "knowledge-unit mutable state must survive reopen");
        expect(restored->sources.front().resource_revision->body_digest.bytes[0] == 0x01,
               "source body digest must survive reopen");
        expect(restored->priority_weight == 0.7,
               "fractional priority weight must round-trip losslessly");
        const auto next = reopened.create_or_get_unit(
            make_request("tenant-a", 0x02, "second")
        );
        expect(next.id.value() == 101,
               "explicit high ids must advance the allocator frontier atomically");
        expect(reopened.scan_by_scope_and_kind(
                   agent_memory::ScopeId{"tenant-order"},
                   agent_memory::KnowledgeUnitKind::Chunk
               ) == std::vector<agent_memory::KnowledgeUnitId>{
                   agent_memory::KnowledgeUnitId{10},
                   agent_memory::KnowledgeUnitId{50}
               }, "index insertion order must survive reopen");
    }

    std::filesystem::remove(path, error);
    return 0;
}

#endif // AGENT_MEMORY_HAS_MDBX
