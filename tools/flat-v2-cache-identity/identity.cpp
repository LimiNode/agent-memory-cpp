#include <agent_memory/domain/Sha256.hpp>
#include <agent_memory/infrastructure/mdbx/MdbxPersistentLexicalIndex.hpp>
#include <agent_memory/infrastructure/mdbx/MdbxRawMarkdownProductIngestion.hpp>

#include <mdbx_containers/KeyValueTable.hpp>

#include <algorithm>
#include <array>
#include <chrono>
#include <cstdint>
#include <filesystem>
#include <iostream>
#include <optional>
#include <stdexcept>
#include <string>
#include <vector>

namespace {

namespace fs = std::filesystem;
using namespace agent_memory;
using Context = std::shared_ptr<MdbxStorageContext>;
using Payload = mdbxc::KeyValueTable<std::string, std::string>;
using Clock = std::chrono::steady_clock;

const ScopeId primary{"a"};
const ScopeId other{"b"};
constexpr const char* prefix = "identity_trial";
constexpr const char* table = "identity_trial_lexical_posting_segments";
constexpr std::size_t payload_limit = 64 * 1024;
using Digest = decltype(sha256(""));

void require(bool condition, const char* what) {
    if(!condition) throw std::runtime_error(what);
}

MdbxPersistentLexicalIndexOptions options(const Context& context, const ScopeId& scope) {
    MdbxPersistentLexicalIndexOptions result;
    result.context = context;
    result.table_prefix = prefix;
    std::array<std::uint8_t, 16> epoch{};
    epoch[0] = 17;
    result.descriptor = {{scope, ProjectionKind::Original, LexicalStatisticsEpoch{epoch}},
                         "original", 1, "standard-v1", "lowercase-v1", {1}};
    result.max_payload_bytes = payload_limit;
    result.max_active_units = 64;
    result.max_total_tokens = 4096;
    return result;
}

FlatLexicalUnitInput input(const ScopeId& scope, std::uint64_t id, const std::string& token) {
    return {scope, KnowledgeUnitId{id}, ProjectionKind::Original,
            ResourceId{"fixture:" + std::to_string(id)}, 1, 1,
            {1, 1, 1, "m0.original.primary_text.v1"}, {token, "common"}};
}

const auto key = std::string{"flat-v2\x1f" "61\x1f"}
    + std::to_string(static_cast<std::uint16_t>(ProjectionKind::Original));

struct Witness {
    std::uint64_t native;
    std::optional<Digest> hash;
    std::optional<std::uint64_t> sequence;
};

Witness observe(const Context& context, Payload& raw, MdbxPersistentLexicalIndex& index) {
    auto txn = context->connection()->transaction(mdbxc::TransactionMode::READ_ONLY);
    Witness result{mdbx_txn_id(txn.handle()), {}, {}};
    const auto value = raw.find(key, txn);
    if(value) {
        require(value->size() <= payload_limit, "fixture payload exceeds cap");
        result.hash = sha256(*value);
    }
    txn.commit();
    try { result.sequence = index.publication_sequence().value(); }
    catch(const std::runtime_error& error) {
        // The corruption case requires the actual full decoder to refuse it.
        // Other controls require an exact sequence and fail if it is absent.
        if(std::string_view(error.what()) != "persistent lexical payload has an invalid size") throw;
    }
    return result;
}

bool matches(MdbxPersistentLexicalIndex& index, const char* token) {
    const auto view = index.read_snapshot();
    const auto id = view.index.find_token_id(token);
    return id && view.index.find_token_stats(*id).has_value();
}

void control(const char* label, bool pass) {
    require(pass, label);
    std::cout << label << "\tPASS\n";
}

void import_independent_source(const Context& context, const fs::path& cas) {
    RawMarkdownProductIngestionOptions config;
    config.context = context;
    config.table_prefix = prefix;
    config.raw_cas_root = cas;
    MdbxRawMarkdownProductIngestion ingress(std::move(config));
    const auto result = ingress.import({other, ResourceId{"fixture:other"},
        "https://example.test/other.md", "# Independent\n\nother canonical source.\n",
        SourceTextOrigin::OriginalText, std::nullopt, 1}, 1);
    require(result.status == RawMarkdownProductImportStatus::Published, "independent import failed");
}

void samples(const Context& context, Payload& raw, MdbxPersistentLexicalIndex& index) {
    for(std::uint64_t id = 2; id <= 64; ++id) index.upsert(input(primary, id, "alpha"));
    const auto owned = raw.find(key).value();
    const auto expected = sha256(owned);
    const auto sequence = index.publication_sequence().value();
    std::array<std::vector<std::int64_t>, 3> timings;
    for(auto& values : timings) values.reserve(101);
    for(std::size_t sample = 0; sample < 101; ++sample) {
        // Rotate the order; each arm includes its own read transaction.
        // Correctness checks and printing stay outside the measured span.
        for(std::size_t slot = 0; slot < timings.size(); ++slot) {
            const auto arm = (sample + slot) % timings.size();
            const auto start = Clock::now();
            if(arm == 0) {
                auto txn = context->connection()->transaction(mdbxc::TransactionMode::READ_ONLY);
                const auto native = mdbx_txn_id(txn.handle());
                txn.commit();
                timings[arm].push_back(std::chrono::duration_cast<std::chrono::nanoseconds>(
                    Clock::now() - start).count());
                require(native != 0, "inactive sample");
            } else if(arm == 1) {
                const auto value = index.publication_sequence().value();
                timings[arm].push_back(std::chrono::duration_cast<std::chrono::nanoseconds>(
                    Clock::now() - start).count());
                require(value == sequence, "unexpected sequence in no-writer sample");
            } else {
                auto txn = context->connection()->transaction(mdbxc::TransactionMode::READ_ONLY);
                const auto payload = raw.find(key, txn);
                require(payload && payload->size() <= payload_limit, "sample payload is missing/oversized");
                const auto hash = sha256(*payload);
                txn.commit();
                timings[arm].push_back(std::chrono::duration_cast<std::chrono::nanoseconds>(
                    Clock::now() - start).count());
                require(hash == expected, "different sample payload in no-writer run");
            }
        }
    }
    std::cout << "payload-bytes\t" << owned.size() << '\n';
    const std::array<const char*, 3> arms{"native-id", "decode-sequence", "own-and-sha256"};
    for(std::size_t arm = 0; arm < timings.size(); ++arm) {
        for(const auto ns : timings[arm]) std::cout << "sample-ns\t" << arms[arm] << '\t' << ns << '\n';
        auto& values = timings[arm];
        std::sort(values.begin(), values.end());
        std::cout << "median-ns\t" << arms[arm] << '\t' << values[values.size() / 2] << '\n';
    }
}

void run(const fs::path& root) {
    const auto context = MdbxStorageContext::open((root / "main").string());
    MdbxPersistentLexicalIndex index(options(context, primary));
    MdbxPersistentLexicalIndex independent(options(context, other));
    Payload raw(context->connection(), table);
    index.upsert(input(primary, 1, "alpha"));
    const auto saved = raw.find(key).value();
    const auto first = observe(context, raw, index);
    require(first.hash && first.sequence && matches(index, "alpha"), "first lexical state is incomplete");

    import_independent_source(context, root / "cas");
    const auto after_canonical = observe(context, raw, index);
    control("canonical-write-alone", after_canonical.native > first.native &&
        after_canonical.hash == first.hash && after_canonical.sequence == first.sequence);
    independent.upsert(input(other, 1, "beta"));
    const auto after_other = observe(context, raw, index);
    control("other-scope-index-write", after_other.native > after_canonical.native &&
        after_other.hash == first.hash && after_other.sequence == first.sequence);

    // Both files contain valid producer-emitted payloads with equal sequence,
    // descriptor, epoch and active layout, but different term content.
    const auto other_context = MdbxStorageContext::open((root / "substitute").string());
    MdbxPersistentLexicalIndex substitute(options(other_context, primary));
    substitute.upsert(input(primary, 1, "omega"));
    Payload substitute_raw(other_context->connection(), table);
    const auto substitute_value = substitute_raw.find(key).value();
    raw.insert_or_assign(key, substitute_value);
    const auto replacement = observe(context, raw, index);
    control("same-sequence-different-valid-bytes",
        replacement.native > after_other.native && replacement.hash != first.hash &&
        replacement.sequence == first.sequence && matches(index, "omega") && !matches(index, "alpha"));

    raw.insert_or_assign(key, "not-a-flat-v2-payload");
    const auto malformed = observe(context, raw, index);
    control("malformed-committed-value", malformed.native > replacement.native &&
        malformed.hash && !malformed.sequence && malformed.hash != replacement.hash);
    require(raw.erase(key), "fixture flat row was not deleted");
    const auto absent = observe(context, raw, index);
    control("row-removed", absent.native > malformed.native && !absent.hash &&
        absent.sequence && absent.sequence != first.sequence);
    raw.insert_or_assign(key, saved);
    const auto recreated = observe(context, raw, index);
    control("same-bytes-recreated", recreated.native > absent.native &&
        recreated.hash == first.hash && recreated.sequence == first.sequence && matches(index, "alpha"));

    index.clear();
    index.upsert(input(primary, 1, "omega"));
    const auto rebuilt = observe(context, raw, index);
    control("ordinary-clear-and-rebuild", rebuilt.native > recreated.native && rebuilt.sequence &&
        rebuilt.sequence > recreated.sequence && rebuilt.hash != recreated.hash && matches(index, "omega"));

    raw.insert_or_assign(key, saved);
    samples(context, raw, index);
}

} // namespace

int main(int argc, char** argv) {
    try {
        require(argc == 2, "usage: flat_v2_cache_identity <new-fixture-directory>");
        const fs::path root(argv[1]);
        require(fs::create_directory(root), "fixture directory already exists");
        run(root);
        return 0;
    } catch(const std::exception& error) {
        std::cerr << "FAIL: " << error.what() << '\n';
        return 1;
    }
}
