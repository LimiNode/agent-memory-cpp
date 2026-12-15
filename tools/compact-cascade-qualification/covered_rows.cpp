// Standalone, opt-in #843 + #844 consumer. No Product API or implicit grant.
#include <agent_memory/infrastructure/mdbx/MdbxCompactDirectoryInternal.hpp>
#include <agent_memory/infrastructure/mdbx/MdbxPopulationInternal.hpp>
#include <agent_memory/infrastructure/mdbx/MdbxRawMarkdownProductIngestion.hpp>
#include <agent_memory/domain/Sha256.hpp>
#include <agent_memory/index/PackedTq1Pq8ScorerInternal.hpp>

#include <algorithm>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <utility>

namespace {

using namespace agent_memory;
namespace dir = compact_directory;
using population::Population;
using Read = mdbxc::ReadBudget;
using Mode = mdbxc::TransactionMode;
using Unit = KnowledgeUnitEnvelope;
using Path = std::filesystem::path;

void require(bool ok, const char* message) {
    if(!ok) throw std::runtime_error(message);
}

template<class Fn>
void refuse(const char* why, Fn run) {
    try { run(); }
    catch(const std::runtime_error& e) {
        if(e.what() == std::string_view(why)) return;
        throw;
    }
    throw std::runtime_error(std::string("accepted: ") + why);
}

std::string hash(std::string_view bytes) {
    std::string text;
    for(auto byte : sha256(bytes)) {
        text.push_back("0123456789abcdef"[byte >> 4]);
        text.push_back("0123456789abcdef"[byte & 15]);
    }
    return text;
}

std::string binding(const Unit& unit) {
    const auto digest = sha256(MdbxKnowledgeUnitStore::encode_envelope_payload(unit));
    return {reinterpret_cast<const char*>(digest.data()), digest.size()};
}

void check(const Path& data, const Path& workspace) {
    // #827: frozen E5 ordinals 54, 137 and 138. Read once; hash the bytes
    // we actually decode. Never trust a second read of the path.
    std::ifstream file(data, std::ios::binary);
    std::string raw(409952, '\0');
    require(file.read(raw.data(), raw.size()) && file.peek() == EOF &&
            hash(raw) == "6fcd0d2f4a0922ba4ffef817f69b3924471d4bb23246b18413935aca73790cdf",
            "wrong #827 fixture");
    std::size_t offset = 384 * 3 * sizeof(float);
    const auto take = [&](auto& row) {
        const auto n = row.size() * sizeof(row.front());
        require(offset <= raw.size() && n <= raw.size()-offset, "fixture extent");
        std::memcpy(row.data(), raw.data()+offset, n);
        offset += n;
    };
    std::vector<float> centres(384 * 4), books(8 * 256 * 48);
    take(centres);
    take(books);
    detail::PackedTq1Pq8Model model(std::move(centres), std::move(books));
    std::vector<float> query;
    std::vector<std::string> bodies, base, residual;
    for(auto length : {123, 690, 263}) {
        std::vector<float> v(384);
        std::vector<std::uint8_t> thq(96);
        take(v);
        take(thq);
        if(query.empty()) query = v;
        const auto side = model.encode_side(v, thq);
        base.emplace_back(reinterpret_cast<const char*>(thq.data()), thq.size());
        residual.emplace_back(reinterpret_cast<const char*>(side.data()), side.size());
        offset += 4; // fixed lengths in the pinned file
        bodies.emplace_back(length, '\0');
        take(bodies.back());
    }
    require(offset == raw.size() && hash(residual[0]+residual[1]+residual[2]) ==
            "43879ba21cbcdda6e82a0eadf876c45ac6854ff656602c430d351e3edc324adf",
            "not the same side as the million-row build");

    require(std::filesystem::create_directory(workspace), "fresh directory required");
    auto ctx = MdbxStorageContext::open((workspace/"trial.db").string());
    MdbxKnowledgeUnitStoreOptions options;
    options.context = ctx;
    options.table_prefix = "trial";
    MdbxKnowledgeUnitStore store(options);
    Population pop(ctx, options.table_prefix);
    RawMarkdownProductIngestionOptions config;
    config.context = ctx;
    config.table_prefix = options.table_prefix;
    config.raw_cas_root = workspace/"cas";
    const ScopeId scope{"de-fixture"};
    std::vector<Unit> documents;
    MdbxRawMarkdownProductIngestion ingest(config);
    for(dir::Id i = 0; i != 3; ++i) {
        auto result = ingest.import(ObservedResource{scope, ResourceId{"sample:"+std::to_string(i)},
            "https://example.test/data-"+std::to_string(i)+".md", bodies[i],
            SourceTextOrigin::OriginalText, std::nullopt, 1});
        if(result.status != RawMarkdownProductImportStatus::Published)
            throw std::runtime_error("import: " + result.diagnostic);
        require(result.resource &&
                result.resource->raw_units.size() == 1, "raw import failed");
        documents.push_back(store.find(result.resource->raw_units.front()).value());
    }

    // Different namespaces: every directory certifies and publishes its own
    // input. Only the subsequent independent join can admit it for discovery.
    const std::string input = hash(raw);
    auto layout = [&](const std::string& tag, dir::Id n) {
        return dir::Layout{sha256(input), sha256(tag), n, 2,
                           {{sha256("binding+thq96:"+input), 128, 2}, {model.identity(), 64, 2}}};
    };
    dir::Work work;
    const auto publish = [&](dir::Directory& directory, const std::vector<unsigned>& ids,
                             unsigned changed, bool wrong_revision) {
        const auto rows = [&](dir::Id layer, dir::Id slot) {
            const unsigned i = ids.at(slot);
            if(layer) return residual.at(slot == changed ? (i + 1) % 3 : i);
            auto copy = documents.at(i);
            if(wrong_revision && !slot) ++copy.revision;
            return binding(copy) + base.at(i);
        };
        auto staged = directory.stage(rows, work);
        return directory.activate(directory.certify(staged, rows, work));
    };
    const auto audit = [&](dir::Directory& directory, const dir::Seal& seal,
                           dir::Id size, unsigned incarnation) {
        dir::Id slot = 0;
        return pop.bootstrap(incarnation, {scope}, [&]() -> std::optional<Unit> {
            if(slot == size) return std::nullopt;
            const auto i = slot++;
            Read budget({64, 4096, 16, 16384, 16});
            auto tx = ctx->connection()->transaction(Mode::READ_ONLY);
            const auto row = directory.read(tx, seal, 0, {i}, budget, work);
            const auto side = directory.read(tx, seal, 1, {i}, budget, work);
            require(row.substr(0, 32) == binding(documents.at(i)), "wrong primary");
            require(row.substr(32) == base.at(i), "wrong common row");
            require(side == residual.at(i), "wrong side");
            return documents.at(i);
        });
    };
    dir::Directory omitted(ctx, "missing", layout("missing", 2));
    const auto two = publish(omitted, {0, 1}, 3, false);
    refuse("coverage differs", [&] { audit(omitted, two, 2, 1); });
    dir::Directory duplicate(ctx, "duplicate", layout("duplicate", 3));
    const auto bad = publish(duplicate, {0, 1, 1}, 3, false);
    refuse("wrong primary", [&] { audit(duplicate, bad, 3, 2); });
    dir::Directory stale(ctx, "stale", layout("stale", 3));
    const auto revision = publish(stale, {0, 1, 2}, 3, true);
    refuse("wrong primary", [&] { audit(stale, revision, 3, 3); });
    dir::Directory mixed(ctx, "mixed", layout("mixed", 3));
    const auto swap = publish(mixed, {0, 1, 2}, 2, false);
    refuse("wrong side", [&] { audit(mixed, swap, 3, 4); });

    dir::Directory good(ctx, "packed", layout("packed", 3));
    const auto seal = publish(good, {0, 1, 2}, 3, false);
    require(audit(good, seal, 3, 5).indexed == 3, "missing coverage");

    // The host retains this pair from the successful audit; neither the
    // request nor an arbitrary newer stamp can substitute either half.
    Read budget({256, 65536, 256, 524288, 256});
    auto snapshot = ctx->connection()->transaction(Mode::READ_ONLY);
    const auto approved = pop.current(scope, 5, snapshot, budget);
    snapshot.commit();
    require(approved.count == 3 && !approved.sequence, "bad bootstrap stamp");

    const auto prepared = model.prepare(query);
    double expected[3]{};
    prepared.score_batch(model.identity(), base[0]+base[1]+base[2],
        residual[0]+residual[1]+residual[2], expected, 3, 3);
    require(expected[0] > expected[1] && expected[0] > expected[2], "expected self match");

    MdbxAuthoritativeArticleHydrationOptions source;
    source.context = ctx;
    source.table_prefix = config.table_prefix;
    source.raw_cas_root = config.raw_cas_root;
    source.expected_manifest_schema_id = "agent_memory.m0_resource_importer.raw_chunks_original@trial";
    source.max_range_bytes = source.max_verified_cas_bytes = 2048;
    const auto score_one = [&](bool deny_first) {
        const auto grant = [&](const ScopeId& key, KnowledgeUnitId id, population::Seq rev) {
            return key == scope && std::any_of(documents.begin() + unsigned(deny_first), documents.end(),
                [&](const Unit& u) { return id == u.id && rev == u.revision; });
        };
        auto tx = ctx->connection()->transaction(Mode::READ_ONLY);
        std::vector<dir::Id> slots;
        for(dir::Id i = 0; i != 3; ++i) {
            const auto& u = documents[i];
            if(!grant(scope, u.id, u.revision)) continue;
            const auto found = pop.member(approved, scope, u.id, tx, budget);
            require(found && binding(*found) == binding(u), "stale document");
            require(population::single_original(*found), "unsupported source profile");
            slots.push_back(i);
        }
        const auto rows = good.read(tx, seal, 0, slots, budget, work);
        const auto sides = good.read(tx, seal, 1, slots, budget, work);
        tx.commit();
        std::string packed;
        for(std::size_t j = 0; j != slots.size(); ++j) {
            require(rows.substr(128*j, 32) == binding(documents[slots[j]]), "wrong slot");
            packed.append(rows, 128*j+32, 96);
        }
        std::vector<double> scores(slots.size());
        prepared.score_batch(model.identity(), packed, sides, scores.data(), slots.size(), 3);
        for(std::size_t j = 0; j != slots.size(); ++j)
            require(scores[j] == expected[slots[j]], "code score drift");
        const auto best = slots[std::max_element(scores.begin(), scores.end()) - scores.begin()];
        const auto& u = documents[best];
        const auto bytes = pop.open_original(approved, scope, u.id, u.revision, source, grant, budget);
        require(bytes == bodies[best] && (!deny_first || best != 0), "wrong verified result");
        return best;
    };
    require(score_one(false) == 0 && score_one(true) != 0, "denied leader");
    KnowledgeUnitMutablePatch patch;
    patch.display_text = "unselected change";
    (void)store.update_mutable_fields(documents[2].id, patch);
    refuse("index not current", [&] { (void)score_one(false); });
    require(pop.advance(scope, 5, 1) == 1, "missing edit");
    refuse("stale scope approval", [&] { (void)score_one(false); });
    refuse("coverage differs", [&] { audit(good, seal, 3, 6); });
}
} // namespace

int main(int argc, char** argv) try {
    require(argc == 3, "expected #827 fixture and new directory");
    check(argv[1], argv[2]);
    std::cout << "covered rows: PASS\n";
    return 0;
} catch(const std::exception& e) {
    std::cerr << e.what() << '\n';
    return 1;
}
