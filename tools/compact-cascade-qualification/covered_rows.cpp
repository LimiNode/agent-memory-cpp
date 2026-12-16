// Opt-in #843 + #844 + #819 consumer. Add #772 for the FP32 control.
// No Product API or implicit grant.
#include <agent_memory/infrastructure/mdbx/MdbxCompactDirectoryInternal.hpp>
#include <agent_memory/infrastructure/mdbx/MdbxPopulationInternal.hpp>
#include <agent_memory/infrastructure/mdbx/MdbxRawMarkdownProductIngestion.hpp>
#include <agent_memory/domain/Sha256.hpp>
#include <agent_memory/index/PackedTq1Pq8ScorerInternal.hpp>
#ifdef AGENT_MEMORY_TEST_BOUNDED_DISCOVERY
#include <agent_memory/lexical/StandardTokenizer.hpp>
#include <agent_memory/retrieval/BoundedDiscoveryInternal.hpp>
#include <agent_memory/retrieval/OriginalProjection.hpp>
#endif

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <map>
#include <numeric>
#include <set>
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

#ifdef AGENT_MEMORY_TEST_BOUNDED_DISCOVERY
// Recompute on the admitted partition. Share the tokenizer, not index
// statistics or scoring functions. Zero-match documents are not hits.
std::map<std::uint64_t, double> lexical_oracle(const std::vector<Unit>& docs, bool deny) {
    StandardTokenizer tokenizer;
    const auto query = tokenizer.tokenize(docs.front().primary_text);
    std::map<std::uint64_t, std::map<std::string, unsigned>> counts;
    std::map<std::string, unsigned> df;
    std::map<std::uint64_t, double> lengths, scores;
    double total = 0;
    for(std::size_t i = deny; i != docs.size(); ++i) {
        const auto id = docs[i].id.value();
        const auto row = tokenizer.tokenize(docs[i].primary_text);
        lengths[id] = static_cast<double>(row.tokens.size());
        total += lengths.at(id);
        for(const auto& token : row.tokens)
            if(++counts[id][token.text] == 1) ++df[token.text];
    }
    const double n = static_cast<double>(lengths.size());
    for(const auto& [id, terms] : counts) {
        const double k = 1.5 * (0.25 + 0.75 * lengths.at(id) * n / total);
        for(const auto& t : query.tokens) {
            const auto term = terms.find(t.text);
            if(term == terms.end()) continue;
            const double idf = std::log((n + 1) / (df.at(t.text) + 0.5));
            scores[id] += idf * (term->second * 2.5 / (term->second + k));
        }
    }
    return scores;
}
#endif

void check(const Path& data, const Path& side_path, const Path& workspace) {
    const bool wide = side_path.empty();
    const dir::Id n = wide ? 256 : 3;
    std::ifstream file(data, std::ios::binary);
    std::string raw(wide ? 938740 : 409952, '\0');
    const auto expected_hash = wide
        ? "599eab2b45b748979d3ba2cb6ab0e515e0678f3e944024280c27a07e410f5ab6"
        : "6fcd0d2f4a0922ba4ffef817f69b3924471d4bb23246b18413935aca73790cdf";
    require(file.read(raw.data(), raw.size()) && file.peek() == EOF &&
            hash(raw) == expected_hash, "wrong fixture");
    std::size_t offset = wide ? 0 : 384 * 3 * sizeof(float);
    const auto take = [&](auto& row) {
        const auto size = row.size() * sizeof(row.front());
        require(offset <= raw.size() && size <= raw.size()-offset, "fixture extent");
        std::memcpy(row.data(), raw.data()+offset, size);
        offset += size;
    };
    const auto value = [&](auto& field) {
        require(offset <= raw.size() && sizeof(field) <= raw.size()-offset, "truncated field");
        std::memcpy(&field, raw.data()+offset, sizeof(field));
        offset += sizeof(field);
    };
    std::vector<float> centres(384 * 4), books(8 * 256 * 48);
    take(centres);
    take(books);
    detail::PackedTq1Pq8Model model(std::move(centres), std::move(books));
    std::vector<float> query;
#ifdef AGENT_MEMORY_TEST_BOUNDED_DISCOVERY
    std::vector<Embedding> vectors;
#endif
    std::ifstream side_stream;
    if(!wide) {
        side_stream.open(side_path, std::ios::binary | std::ios::ate);
        require(side_stream && side_stream.tellg() == 64'000'000, "wrong final64 extent");
    }
    std::vector<dir::Id> ordinals_in_file{54, 137, 138};
    std::vector<double> inverse{0.9926758328240051, 0.6870403388584156, 0.7345325519465886};
    ordinals_in_file.resize(n);
    inverse.resize(n);
    std::vector<std::string> bodies, base, residual;
    std::string packed_all, side_all;
    for(dir::Id i = 0; i != n; ++i) {
        std::uint32_t length;
        auto& slot = ordinals_in_file[i];
        if(wide) {
            value(slot);
            value(length);
            value(inverse[i]);
            require(slot < 1000000 && (!i || slot > ordinals_in_file[i-1]), "bad ordinal");
        }
        std::vector<float> v(384);
        take(v);
        base.emplace_back(96, '\0');
        take(base.back());
        if(query.empty()) query = v;
        residual.emplace_back(64, '\0');
        if(wide) take(residual.back());
        else {
            require(bool(side_stream.seekg(slot * 64).read(residual.back().data(), 64)), "short final64 row");
            value(length);
        }
#ifdef AGENT_MEMORY_TEST_BOUNDED_DISCOVERY
        vectors.push_back({std::move(v)});
#endif
        require(length && length <= 1024, "not a single chunk");
        bodies.emplace_back(length, '\0');
        take(bodies.back());
        packed_all += base.back();
        side_all += residual.back();
    }
    require(offset == raw.size() && (wide || hash(side_all) ==
            "43879ba21cbcdda6e82a0eadf876c45ac6854ff656602c430d351e3edc324adf"),
            "unexpected fixture tail or side");
    const auto prepared = model.prepare(query);
    std::vector<double> expected(n);
    prepared.score_batch(model.identity(), packed_all, side_all, expected.data(), n, n);
    for(dir::Id i = 0; i != n; ++i)
        require(std::abs(expected[i] - inverse[i]) <= 1e-12, "packed inverse mismatch");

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
    for(dir::Id i = 0; i != n; ++i) {
        const ResourceId resource{"sample:"+std::to_string(i)};
        auto result = ingest.import(ObservedResource{scope, resource,
            "https://example.test/data-"+std::to_string(i)+".md", bodies[i],
            SourceTextOrigin::OriginalText, std::nullopt, 1});
        if(result.status != RawMarkdownProductImportStatus::Published)
            throw std::runtime_error("import: " + result.diagnostic);
        require(result.resource &&
                result.resource->raw_units.size() == 1, "raw import failed");
        documents.push_back(store.find(result.resource->raw_units.front()).value());
        const auto& u = documents.back();
        const auto& revision = result.resource->revision;
        require(u.primary_text == bodies[i] && u.scope_id == scope && population::single_original(u) &&
                revision.resource_id == resource && revision.body_digest &&
                revision.body_digest->algorithm == ResourceBodyDigestAlgorithm::Sha256 &&
                revision.body_digest->bytes == sha256(bodies[i]), "wrong imported body");
        const auto& src = u.sources.front();
        const auto& ref = *src.resource_revision;
        require(src.excerpt.offset == 0 && src.excerpt.length == bodies[i].size() &&
                src.resource_id == resource && ref.resource_id == resource &&
                ref.generation == revision.generation &&
                ref.body_digest.algorithm == revision.body_digest->algorithm &&
                ref.body_digest.bytes == revision.body_digest->bytes, "wrong imported revision");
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
            if(layer) return residual.at(slot == changed ? (i + 1) % n : i);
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
    std::vector<unsigned> ids(n);
    std::iota(ids.begin(), ids.end(), 0);
    dir::Directory omitted(ctx, "missing", layout("missing", n - 1));
    const auto missing = publish(omitted, ids, n, false);
    refuse("coverage differs", [&] { audit(omitted, missing, n - 1, 1); });
    dir::Directory duplicate(ctx, "duplicate", layout("duplicate", n));
    ids.back() = n - 2;
    const auto bad = publish(duplicate, ids, n, false);
    refuse("wrong primary", [&] { audit(duplicate, bad, n, 2); });
    ids.back() = n - 1;
    dir::Directory stale(ctx, "stale", layout("stale", n));
    const auto revision = publish(stale, ids, n, true);
    refuse("wrong primary", [&] { audit(stale, revision, n, 3); });
    dir::Directory mixed(ctx, "mixed", layout("mixed", n));
    const auto swap = publish(mixed, ids, n - 1, false);
    refuse("wrong side", [&] { audit(mixed, swap, n, 4); });
    dir::Directory permuted(ctx, "permuted", layout("permuted", n));
    std::swap(ids[1], ids.back());
    const auto reordered = publish(permuted, ids, n, false);
    refuse("wrong primary", [&] { audit(permuted, reordered, n, 5); });
    std::swap(ids[1], ids.back());

    dir::Directory good(ctx, "packed", layout("packed", n));
    const auto seal = publish(good, ids, n, false);
    const auto census = audit(good, seal, n, 6);
    require(census.indexed == n && census.primary_rows == 2 * n + 3, "missing coverage");
    std::cout << "audited " << n << " rows, " << census.primary_rows << " physical\n";

    // The host retains this pair from the successful audit; neither the
    // request nor an arbitrary newer stamp can substitute either half.
    Read budget({256, 65536, 16384, 16 * 1024 * 1024, 16384});
    auto snapshot = ctx->connection()->transaction(Mode::READ_ONLY);
    const auto approved = pop.current(scope, 6, snapshot, budget);
    snapshot.commit();
    require(approved.count == n && !approved.sequence, "bad bootstrap stamp");

    MdbxAuthoritativeArticleHydrationOptions source;
    source.context = ctx;
    source.table_prefix = config.table_prefix;
    source.raw_cas_root = config.raw_cas_root;
    source.expected_manifest_schema_id = "agent_memory.m0_resource_importer.raw_chunks_original@trial";
    source.max_range_bytes = source.max_verified_cas_bytes = 2048;
    std::map<std::uint64_t, population::Seq> grants;
    for(const auto& u : documents)
        require(grants.emplace(u.id.value(), u.revision).second, "repeated primary");
    const auto score_one = [&](bool deny_first) {
        const auto grant = [&](const ScopeId& key, KnowledgeUnitId id, population::Seq rev) {
            const auto found = grants.find(id.value());
            return key == scope && found != grants.end() && found->second == rev &&
                   (!deny_first || id != documents.front().id);
        };
        auto tx = ctx->connection()->transaction(Mode::READ_ONLY);
        std::vector<dir::Id> slots;
        std::vector<KnowledgeUnitId> owners;
        for(dir::Id i = 0; i != n; ++i) {
            const auto& u = documents[i];
            if(!grant(scope, u.id, u.revision)) continue;
            owners.push_back(u.id);
            slots.push_back(i);
        }
        const auto verified = pop.members(approved, scope, owners, tx, budget);
        for(std::size_t j = 0; j != slots.size(); ++j) {
            const auto& u = documents[slots[j]];
            const auto& found = verified.at(j);
            require(found && binding(*found) == binding(u), "stale document");
            require(population::single_original(*found), "unsupported source profile");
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
        prepared.score_batch(model.identity(), packed, sides, scores.data(), slots.size(), n);
        for(std::size_t j = 0; j != slots.size(); ++j)
            require(scores[j] == expected[slots[j]], "code score drift");
        const auto best = slots[std::max_element(scores.begin(), scores.end()) - scores.begin()];
        const auto& u = documents[best];
        const auto bytes = pop.open_original(approved, scope, u.id, u.revision, source, grant, budget);
        require(bytes == bodies[best] && (!deny_first || best != 0), "wrong verified result");
        return best;
    };
    const auto second = score_one(true);
    require(score_one(false) == 0 && ordinals_in_file[second] == (wide ? 8006u : 138u),
            "denied leader");
    std::cout << "packed: " << ordinals_in_file.front() << " -> " << ordinals_in_file[second] << '\n';
#ifdef AGENT_MEMORY_TEST_BOUNDED_DISCOVERY
    // Separate FP32 control on the same frozen E5 rows. The query is
    // self-retrieval, not a held-out query or a new inference result.
    namespace bd = agent_memory::bounded_discovery;
    const auto tag = [](std::string_view text) {
        return BlobDigest{BlobDigestAlgorithm::Sha256, sha256(text)};
    };
    const auto root = BlobDigest{BlobDigestAlgorithm::Sha256, approved.root};
    const auto manifest = tag(raw);
    std::string bindings;
    for(const auto& u : documents) bindings += binding(u);
    const auto ordinals = tag(bindings);
    const bd::Space space{{"de-e5-fixture", 384}, "document", tag("frozen E5:" + input), tag("raw input")};
    const bd::LayerId layer{1};
    const auto lexical = tag("StandardTokenizer BM25 1.5 0.75");
    const auto cosine = tag("FP32 Cosine");
    const auto incarnation = std::to_string(approved.incarnation);
    const auto& text = bodies.front();
    bd::SearchRequest request{"self", {text, {}, 1, {}},
        {{{"q", text, bd::Derivation::Original, "", 2*n}}, 1, 2*n}, {{"self", "q", text, space, {query}}}};
    bd::IndexBuild build;
    build.layers.push_back({layer, bd::Codec::Fp32, space, 1536, manifest, {}, {}});
    build.storage.push_back({layer, bd::Layout::DocMajor, n, 1});
    const bd::ResolvedRetrievalPlan plan{1, approved.incarnation, "self", scope.value(),
        {{"body", incarnation, approved.generation, lexical, root, ordinals, {}},
         {"e5", incarnation, approved.generation, cosine, manifest, ordinals, {layer}}},
        {{{"q", "body", bd::Route::Postings, {}, {}, {}, bd::Scorer::Bm25, {}, n, lexical, {},
           Bm25Options{1.5F, 0.75F}},
          {"q", "e5", bd::Route::Flat, space, {}, layer, bd::Scorer::Cosine, {}, n, cosine}},
         bd::Fusion::Rrf60, std::move(build), n, {}}, request};
    bd::LayerBindings published{manifest, {plan.indexes.back()}, {}};
    for(std::size_t i = 0; i != documents.size(); ++i) {
        const auto& u = documents[i];
        const auto& v = vectors[i].values;
        published.rows.emplace(u.id.value(), bd::VectorBinding{
            make_original_projection(u, u.revision).version, u.content_hash,
            tag({reinterpret_cast<const char*>(v.data()), v.size() * sizeof(float)})});
    }
    // Two (id,score,rank) lists and one fused id list, then the original bytes.
    constexpr std::size_t per_hit = 2 * 16 + 8;
    auto full = per_hit * documents.size() + bodies.front().size();
    const auto hybrid = [&](bool deny, bool revoke, std::size_t opens, std::size_t output) {
        bd::Population window{plan.frontier, plan.indexes, {}, {}, {{layer, published}}};
        // Check the *same* approved population in one reader. A stamp
        // from the latest transaction cannot replace the approved pair.
        Read reads({256, 65536, 8192, 8 * 1024 * 1024, 8192});
        auto tx = ctx->connection()->transaction(Mode::READ_ONLY);
        std::vector<KnowledgeUnitId> owners;
        for(const auto& u : documents) owners.push_back(u.id);
        auto verified = pop.members(approved, scope, owners, tx, reads);
        require(reads.usage().probes == (wide ? 804u : 28u), "unexpected membership reads");
        for(std::size_t i = 0; i != documents.size(); ++i) {
            const auto& u = documents[i];
            auto& found = verified.at(i);
            require(found && binding(*found) == binding(u), "stale hybrid owner");
            require(population::single_original(*found), "unsupported hybrid owner");
            auto projection = make_original_projection(*found, found->revision);
            const bool allowed = !deny || i != 0;
            window.grants.emplace(u.id.value(), bd::Grant{projection.version, u.content_hash, allowed});
            window.rows.push_back({std::move(*found), std::move(projection), {}});
            if(allowed) window.rows.back().vectors.emplace(layer, vectors[i]);
        }
        tx.commit();
        bd::SelectionEvidence proof(plan);
        bd::OperationBudget work_limit{{}, 65536};
        work_limit.remaining.fill(1024 * 1024);
        work_limit.remaining[bd::ScoredRows] = 2 * (n - unsigned(deny));
        work_limit.remaining[bd::CasOpens] = opens;
        work_limit.remaining[bd::OutputBytes] = output;
        const auto attempt = bd::discover(request, plan, proof, window, work_limit);
        const auto* hits = std::get_if<bd::Discovery>(&attempt);
        require(hits && hits->coverage == bd::Coverage::Exhaustive && hits->ranks.size() == 2 &&
                !work_limit.remaining[bd::ScoredRows] && hits->order.size() == n - unsigned(deny),
                "incomplete hybrid window");
        const auto first = documents.front().id.value();
        const auto& dense = hits->ranks.back();
        const auto& lexical_hits = hits->ranks.front();
        require(dense.size() == hits->order.size() && !lexical_hits.empty() &&
                (wide || lexical_hits.size() == dense.size()), "incomplete hybrid evidence");
        // Independent double cosine and rational RRF60 (only two ranks).
        std::map<bd::Unit, double> cosine_by_id;
        for(std::size_t i = deny; i != n; ++i) {
            double dot = 0, q2 = 0, v2 = 0;
            for(std::size_t d = 0; d != query.size(); ++d) {
                const double q = query[d], v = vectors[i].values[d];
                dot += q * v;
                q2 += q * q;
                v2 += v * v;
            }
            cosine_by_id.emplace(documents[i].id.value(), dot / std::sqrt(q2 * v2));
        }
        const auto bm25 = lexical_oracle(documents, deny);
        require(bm25.size() == lexical_hits.size(), "wrong lexical support");
        for(const auto& hit : lexical_hits)
            require(std::abs(hit.score - bm25.at(hit.id)) < 1e-5 * std::max(1.0, bm25.at(hit.id)),
                    "wrong lexical score");
        std::map<bd::Unit, std::pair<unsigned, unsigned>> fractions;
        for(const auto& route : hits->ranks) {
            std::set<bd::Unit> seen;
            for(const auto& hit : route) {
                require(cosine_by_id.count(hit.id) && seen.insert(hit.id).second &&
                        hit.rank == seen.size(), "invalid arm hit");
                if(hit.rank > 1) {
                    const auto& prev = route[hit.rank - 2];
                    require(prev.score > hit.score || (prev.score == hit.score && prev.id < hit.id),
                            "wrong arm order");
                }
                auto& f = fractions[hit.id];
                if(!f.second) f = {0, 1};
                const unsigned denom = 60 + hit.rank;
                f.first = f.first * denom + f.second;
                f.second *= denom;
            }
        }
        for(const auto& hit : dense)
            require(std::abs(hit.score - cosine_by_id.at(hit.id)) < 1e-5, "wrong cosine");
        std::vector<bd::Unit> fused;
        for(const auto& item : fractions) fused.push_back(item.first);
        std::sort(fused.begin(), fused.end(), [&](bd::Unit l, bd::Unit r) {
            const auto x = fractions.at(l), y = fractions.at(r);
            const auto a = x.first * y.second, b = y.first * x.second;
            return a == b ? l < r : a > b;
        });
        require((deny || (lexical_hits.front().id == first && dense.front().id == first)) &&
                fused == hits->order, "wrong fused order");
        const auto emitted = (dense.size() + lexical_hits.size()) * 16 + fused.size() * 8;
        const auto id = KnowledgeUnitId{hits->order.front()};
        const auto it = std::find_if(documents.begin(), documents.end(),
            [&](const Unit& u) { return u.id == id; });
        require(it != documents.end(), "unknown hybrid result");
        const auto length = it->sources.front().excerpt.length;
        const auto& g = window.grants.at(id.value());
        unsigned checks = 0;
        const auto grant = [&](const ScopeId& key, KnowledgeUnitId unit, population::Seq rev) {
            return key == scope && unit == id && rev == g.version.unit_revision_at_build &&
                   g.allowed && (++checks == 1 || !revoke);
        };
        const auto open = [&] {
            bd::WorkVector exact{};
            exact[bd::CasOpens] = 1;
            exact[bd::OutputBytes] = length;
            require(work_limit.charge(exact, 0, 0), "insufficient exact budget");
            return pop.open_original(approved, scope, id, g.version.unit_revision_at_build,
                                     source, grant, reads);
        };
        if(!opens) full = emitted + length;
        if(!opens || output < emitted + length) {
            refuse("insufficient exact budget", open);
            require(!checks && work_limit.remaining[bd::CasOpens] == opens &&
                    work_limit.remaining[bd::OutputBytes] == output - emitted, "partial exact charge");
            return false;
        }
        if(revoke) refuse("unavailable exact source", open);
        else {
            std::cout << "hybrid: " << dense.size() << " dense, " << lexical_hits.size()
                      << " lexical, " << emitted << " ranking bytes, winner "
                      << ordinals_in_file.at(it - documents.begin()) << ", " << length << " source bytes\n";
            const auto bytes = open();
            require(bytes.size() == length && bytes == bodies.at(it - documents.begin()),
                    "wrong hybrid source");
        }
        require(checks == 2 && !work_limit.remaining[bd::CasOpens] &&
                work_limit.remaining[bd::OutputBytes] == output - emitted - length,
                "missing grant check or incorrect charge");
        return true;
    };
    require(!hybrid(false, false, 0, full), "zero open limit ignored");
    require(!hybrid(false, false, 1, full - 1), "one-byte shortfall ignored");
    require(hybrid(false, false, 1, full), "no positive opening");
    require(hybrid(true, false, 1, 16384), "no alternative opening");
    require(hybrid(true, true, 1, 16384), "revocation did not reach opener");
#endif
    KnowledgeUnitMutablePatch patch;
    patch.display_text = "unselected change";
    (void)store.update_mutable_fields(documents.back().id, patch);
    refuse("index not current", [&] { (void)score_one(false); });
    require(pop.advance(scope, 6, 1) == 1, "missing edit");
    refuse("stale scope approval", [&] { (void)score_one(false); });
#ifdef AGENT_MEMORY_TEST_BOUNDED_DISCOVERY
    refuse("stale scope approval", [&] { hybrid(false, false, 1, full); });
    std::cout << "bounded hybrid and source checks: PASS\n";
#endif
    refuse("coverage differs", [&] { audit(good, seal, n, 7); });
}
} // namespace

int main(int argc, char** argv) try {
    require(argc == 3 || argc == 4, "expected fixture, optional side64.bin and new directory");
    check(argv[1], argc == 4 ? Path(argv[2]) : Path{}, argv[argc-1]);
    std::cout << "covered rows: PASS\n";
    return 0;
} catch(const std::exception& e) {
    std::cerr << e.what() << '\n';
    return 1;
}
