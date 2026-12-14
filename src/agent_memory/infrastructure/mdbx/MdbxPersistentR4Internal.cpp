#include "MdbxPersistentR4Internal.hpp"

#include <agent_memory/domain/Sha256.hpp>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <limits>
#include <map>
#include <numeric>
#include <stdexcept>
#include <string_view>
#include <utility>

namespace agent_memory::mdbx_detail {
namespace {
using namespace index_detail;

constexpr std::size_t seeds = kModernR4SeedOrder.size();
constexpr std::size_t addresses_cap = 32;
constexpr std::size_t max_representative_bytes = addresses_cap * kMaxR4RepresentativesPerAddress * (384 + 4);
constexpr std::size_t coarse_bytes_cap = addresses_cap * compact_int8_dimensions;
constexpr std::string_view route_recipe = "nonlearned-r4-384-k1-mean-k16-prefix-v1";
static_assert(sizeof(float) == 4 && std::numeric_limits<float>::is_iec559);

[[noreturn]] void reject(const char* reason) { throw std::invalid_argument(reason); }
ByteView view(const ByteBuffer& bytes) { return {bytes.data(), bytes.size()}; }

void write32(ByteBuffer& out, std::uint32_t value) {
    for(unsigned i = 0; i < 32; i += 8) out.push_back(static_cast<std::uint8_t>(value >> i));
}

class RouteBlockReader final {
public:
    explicit RouteBlockReader(ByteView bytes) : m_bytes(bytes) {
        if(!bytes.data) reject("missing compact R4 parameters");
    }
    const std::uint8_t* take(std::size_t count) {
        if(count > m_bytes.size - m_position) reject("truncated compact R4 parameters");
        const auto* start = m_bytes.data + m_position;
        m_position += count;
        return start;
    }
    std::uint32_t number() {
        const auto* bytes = take(4);
        std::uint32_t result = 0;
        for(unsigned i = 0; i < 4; ++i) result |= std::uint32_t{bytes[i]} << (8 * i);
        return result;
    }
    void finish() const { if(m_position != m_bytes.size) reject("extra compact R4 parameter bytes"); }
private:
    ByteView m_bytes;
    std::size_t m_position = 0;
};

void check_route_parameters(const R4ReferenceSeed& seed, std::uint32_t documents) {
    if(seed.addresses.empty() || seed.addresses.size() > addresses_cap ||
       seed.supplied_model_id != route_recipe ||
       seed.k1_dimension_scales.size() != compact_int8_dimensions || seed.k1_aosoa32.size() != coarse_bytes_cap ||
       seed.k16_records.empty() || seed.k16_records.size() > max_representative_bytes)
        reject("R4 parameters exceed first compact profile geometry");
    std::size_t remaining = documents;
    for(const auto& address : seed.addresses) {
        if(address.documents.size() > remaining) reject("compact R4 partition exceeds document extent");
        remaining -= address.documents.size();
    }
    if(remaining != 0) reject("compact R4 partition does not cover its document extent");
}

ByteBuffer encode_route_parameters(const R4ReferenceSeed& seed, const std::vector<CompactDigest>& posting_digests) {
    ByteBuffer bytes;
    write32(bytes, seed.seed);
    write32(bytes, static_cast<std::uint32_t>(seed.supplied_model_id.size()));
    bytes.insert(bytes.end(), seed.supplied_model_id.begin(), seed.supplied_model_id.end());
    write32(bytes, static_cast<std::uint32_t>(seed.addresses.size()));
    for(const auto scale : seed.k1_dimension_scales) {
        std::uint32_t bits = 0;
        std::memcpy(&bits, &scale, sizeof(bits));
        write32(bytes, bits);
    }
    bytes.insert(bytes.end(), seed.k1_aosoa32.begin(), seed.k1_aosoa32.end());
    write32(bytes, static_cast<std::uint32_t>(seed.k16_records.size()));
    bytes.insert(bytes.end(), seed.k16_records.begin(), seed.k16_records.end());
    std::size_t index = 0;
    for(const auto& address : seed.addresses) {
        write32(bytes, address.numeric_address);
        write32(bytes, address.first_representative);
        write32(bytes, address.representative_count);
        if(address.documents.size() > compact_int8_max_rows) reject("R4 posting exceeds compact profile geometry");
        write32(bytes, static_cast<std::uint32_t>(address.documents.size()));
        const auto& digest = posting_digests.at(index++);
        bytes.insert(bytes.end(), digest.begin(), digest.end());
    }
    return bytes;
}

CompactDigest digest_bytes(ByteView block) {
    return sha256({reinterpret_cast<const char*>(block.data), block.size});
}

void hash_block(Sha256Accumulator& hash, ByteView block) {
    ByteBuffer length;
    write32(length, static_cast<std::uint32_t>(block.size));
    hash.update({reinterpret_cast<const char*>(length.data()), length.size()});
    hash.update({reinterpret_cast<const char*>(block.data), block.size});
}

struct PackedRoute final {
    std::array<ByteBuffer, seeds> parameters;
    std::vector<ByteBuffer> memberships;
    CompactDigest identity;
};

PackedRoute pack_route(const R4ReferenceInput& route) {
    if(route.document_count == 0 || route.document_count > compact_int8_max_rows ||
       route.generation_id.empty() || route.generation_id.size() > 128)
        reject("invalid compact R4 generation geometry");
    for(const auto& seed : route.seeds) check_route_parameters(seed, route.document_count);
    // Validate real partition coverage before publishing the digested posting directory.
    static_cast<void>(ModernR4ReferenceRoute{R4ReferenceInput{route}});
    PackedRoute result;
    Sha256Accumulator hash;
    for(std::size_t s = 0; s < seeds; ++s) {
        std::vector<CompactDigest> posting_digests;
        for(const auto& address : route.seeds[s].addresses) {
            const auto& encoded = result.memberships.emplace_back(
                encode_compact_memberships(address.documents, route.document_count));
            posting_digests.push_back(digest_bytes(view(encoded)));
        }
        result.parameters[s] = encode_route_parameters(route.seeds[s], posting_digests);
        hash_block(hash, view(result.parameters[s]));
    }
    result.identity = hash.finish();
    return result;
}

std::pair<R4StagedSeed, std::vector<CompactDigest>> decode_route_parameters(ByteView data) {
    RouteBlockReader reader(data);
    R4StagedSeed result{};
    result.seed = reader.number();
    const auto model_length = reader.number();
    if(model_length == 0 || model_length > 128) reject("invalid compact R4 model length");
    result.supplied_model_id.assign(reinterpret_cast<const char*>(reader.take(model_length)), model_length);
    if(result.supplied_model_id != route_recipe) reject("incompatible compact R4 route recipe");
    const auto count = reader.number();
    if(count == 0 || count > addresses_cap) reject("invalid compact R4 address count");
    for(std::size_t i = 0; i < compact_int8_dimensions; ++i) {
        const auto bits = reader.number();
        float scale = 0;
        std::memcpy(&scale, &bits, sizeof(scale));
        result.k1_dimension_scales.push_back(scale);
    }
    const auto* k1 = reader.take(coarse_bytes_cap);
    result.k1_aosoa32.assign(k1, k1 + coarse_bytes_cap);
    const auto k16_size = reader.number();
    if(k16_size == 0 || k16_size > max_representative_bytes) reject("invalid compact R4 K16 extent");
    const auto* k16 = reader.take(k16_size);
    result.k16_records.assign(k16, k16 + k16_size);
    std::vector<CompactDigest> posting_digests;
    for(std::uint32_t i = 0; i < count; ++i) {
        const auto address = reader.number(), first = reader.number(), reps = reader.number(), members = reader.number();
        if(reps == 0 || reps > kMaxR4RepresentativesPerAddress || members < reps || members > compact_int8_max_rows)
            reject("invalid compact R4 representative or membership count");
        result.addresses.push_back({address, first, static_cast<std::uint8_t>(reps), members});
        auto& digest = posting_digests.emplace_back();
        std::copy_n(reader.take(digest.size()), digest.size(), digest.begin());
    }
    reader.finish();
    return {std::move(result), std::move(posting_digests)};
}

struct PostingIdentity final {
    std::uint32_t ordinal;
    CompactDigest digest;
};

struct OpenRoute final {
    R4StagedInput parameters;
    std::map<std::pair<std::uint32_t, std::uint32_t>, PostingIdentity> directory;
};

Embedding normalized_query(const Embedding& input) {
    double squared_norm = 0;
    for(double value : input.values) {
        if(!std::isfinite(value)) reject("nonfinite compact R4 query");
        squared_norm += value * value;
    }
    if(squared_norm == 0) reject("zero compact R4 query");
    const auto norm = std::sqrt(squared_norm);
    Embedding result{input.values};
    for(auto& value : result.values) value = static_cast<float>(static_cast<double>(value) / norm);
    return result;
}

OpenRoute open_route(const MdbxCompactGeneration::ActiveRead& opened, const mdbxc::Transaction& read,
                     const CompactInt8Descriptor& descriptor, std::size_t& remaining) {
    if(opened.layout().block_counts[0] != seeds + 1) reject("incompatible compact R4 parameter families");
    OpenRoute route{{"compact-r4-int8-v1", descriptor.documents, {}}, {}};
    std::uint32_t membership = 0;
    Sha256Accumulator hash;
    for(std::uint32_t s = 0; s < seeds; ++s) {
        const auto parameters = opened.read_blocks(read, {{CompactBlockFamily::Route, s + 1}}, remaining);
        hash_block(hash, view(parameters[0]));
        auto decoded = decode_route_parameters(view(parameters[0]));
        auto& seed = route.parameters.seeds[s];
        seed = std::move(decoded.first);
        for(std::size_t i = 0; i < decoded.second.size(); ++i) {
            if(!route.directory.emplace(std::make_pair(seed.seed, seed.addresses[i].numeric_address),
                                        PostingIdentity{membership++, decoded.second[i]}).second)
                reject("duplicate compact R4 posting directory entry");
        }
    }
    if(membership != opened.layout().block_counts[1] || hash.finish() != descriptor.routing_identity)
        reject("compact R4 routing identity mismatch");
    return route;
}

} // namespace

CompactDigest compact_r4_routing_identity(const R4ReferenceInput& route) { return pack_route(route).identity; }

CompactPackedProfile PackedR4Models::profile() const {
    if(thq.dimensions() != compact_int8_dimensions || space == CompactDigest{} ||
       transform == CompactDigest{} || producer == CompactDigest{})
        reject("missing compact packed model dependency");
    return {space, transform, producer, thq.profile_id(coordinate_profile()), final_model.identity()};
}

CompactDigest PackedR4Models::coordinate_profile() const {
    Sha256Accumulator hash;
    hash.update("original-384;unit-coordinates;strict-gt;lsb;tq1-pq8-f64-builder-v1");
    for(const auto* dependency : {&space, &transform, &producer})
        hash.update({reinterpret_cast<const char*>(dependency->data()), dependency->size()});
    return hash.finish();
}

static void require_profile(const CompactInt8Descriptor& descriptor, const PackedR4Models* models) {
    if(descriptor.packed.has_value() != (models != nullptr)) throw CompactGenerationMismatch{};
    if(!models) return;
    const auto actual = models->profile();
    const auto& expected = *descriptor.packed;
    if(actual.space != expected.space || actual.transform != expected.transform ||
       actual.producer != expected.producer || actual.thq != expected.thq ||
       actual.final_model != expected.final_model) throw CompactGenerationMismatch{};
}

static void publish_rows(const MdbxCompactGeneration& store, const mdbxc::Transaction& write,
                        std::uint64_t id, std::optional<std::uint64_t> expected_active,
                        const CompactInt8Descriptor& descriptor, const NonlearnedR4Build& built,
                        const std::vector<CompactCanonicalBinding>& bindings, std::size_t& bytes_remaining,
                        const PackedR4Models* models, const std::vector<NonlearnedR4Document>* documents) {
    require_profile(descriptor, models);
    const auto blocks = compact_int8_block_count(descriptor);
    if(built.route.document_count != descriptor.documents || built.units_by_ordinal.size() != descriptor.documents ||
       bindings.size() != descriptor.documents || built.document_codes.size() != descriptor.documents * compact_int8_dimensions)
        reject("invalid compact R4 generation population geometry");
    const auto packed = pack_route(built.route);
    if(packed.identity != descriptor.routing_identity) reject("compact R4 source plan does not match route parameters");
    std::set<KnowledgeUnitId> seen;
    for(std::size_t i = 0; i < bindings.size(); ++i) {
        if(bindings[i].unit != built.units_by_ordinal[i] || !seen.insert(bindings[i].unit).second)
            reject("compact R4 build has conflicting numeric identities");
    }
    const auto typed = encode_compact_int8_descriptor(descriptor);
    store.begin(write, id, {compact_int8_profile(descriptor),
        {static_cast<std::uint32_t>(seeds + 1), static_cast<std::uint32_t>(packed.memberships.size()), blocks, blocks * (models ? 2U : 1U)}});
    store.put(write, id, {CompactBlockFamily::Route, 0}, view(typed));
    for(std::uint32_t s = 0; s < seeds; ++s) store.put(write, id, {CompactBlockFamily::Route, s + 1}, view(packed.parameters[s]));
    for(std::uint32_t i = 0; i < packed.memberships.size(); ++i)
        store.put(write, id, {CompactBlockFamily::Membership, i}, view(packed.memberships[i]));
    for(std::uint32_t b = 0; b < blocks; ++b) {
        const auto from = b * compact_int8_rows_per_block;
        const auto to = std::min(descriptor.documents, from + compact_int8_rows_per_block);
        const auto binding_rows = encode_compact_bindings(descriptor, b, {bindings.begin() + from, bindings.begin() + to});
        store.put(write, id, {CompactBlockFamily::CanonicalBinding, b}, view(binding_rows));
        if(models) {
            ByteBuffer base, side;
            for(auto ordinal = from; ordinal < to; ++ordinal) {
                const auto& doc = documents->at(ordinal);
                const std::vector<float> fp(doc.coordinates.begin(), doc.coordinates.end());
                const auto code = models->thq.encode(fp);
                const auto residual = models->final_model.encode_side(fp, code);
                base.insert(base.end(), code.begin(), code.end());
                side.insert(side.end(), residual.begin(), residual.end());
            }
            store.put(write, id, {CompactBlockFamily::DocumentCode, b}, view(base));
            store.put(write, id, {CompactBlockFamily::DocumentCode, blocks + b}, view(side));
            continue;
        }
        const ByteView codes{built.document_codes.data() + from * compact_int8_dimensions,
                             (to - from) * compact_int8_dimensions};
        for(auto ordinal = from; ordinal < to; ++ordinal) (void)compact_int8_code_row(descriptor, b, codes, ordinal);
        store.put(write, id, {CompactBlockFamily::DocumentCode, b}, codes);
    }
    store.seal_and_activate(write, id, expected_active, bytes_remaining);
}

void publish_compact_r4(const MdbxCompactGeneration& store, const mdbxc::Transaction& write,
                        std::uint64_t id, std::optional<std::uint64_t> expected_active,
                        const CompactInt8Descriptor& descriptor, const NonlearnedR4Build& built,
                        const std::vector<CompactCanonicalBinding>& bindings, std::size_t& bytes_remaining) {
    publish_rows(store, write, id, expected_active, descriptor, built, bindings, bytes_remaining, nullptr, nullptr);
}

void publish_packed_r4(const MdbxCompactGeneration& store, const mdbxc::Transaction& write,
                       std::uint64_t id, std::optional<std::uint64_t> expected_active,
                       const CompactInt8Descriptor& descriptor, const PackedR4Models& models,
                       const std::vector<NonlearnedR4Document>& documents,
                       const std::vector<CompactCanonicalBinding>& bindings, std::size_t& bytes_remaining) {
    if(!descriptor.packed || documents.size() != descriptor.documents) reject("unbound packed population");
    (void)compact_int8_block_count(descriptor);
    const auto route = build_nonlearned_r4("packed-stage", documents);
    publish_rows(store, write, id, expected_active, descriptor, route, bindings, bytes_remaining, &models, &documents);
}

PersistentR4Result query_compact_r4(
    const MdbxCompactGeneration& store, const mdbxc::Transaction& read, const CompactInt8Descriptor& descriptor,
    const CompactCanonicalPopulation& expected, const std::set<KnowledgeUnitId>& eligible,
    const Embedding& query, const R4ReferenceLimits& limits, std::size_t limit,
    std::size_t& bytes_remaining, std::size_t max_score_code_bytes,
    std::optional<CompactGenerationIdentity> required_generation, PackedR4Execution packed) try {
    if(packed.models && packed.model_bytes < 403968) throw CompactByteBudgetExceeded{};
    require_profile(descriptor, packed.models);
    if(packed.models && (!required_generation || packed.shortlist > limit))
        reject("unapproved packed query");
    (void)compact_int8_block_count(descriptor);
    if(query.values.size() != compact_int8_dimensions || limit == 0 || limit > 1024 ||
       expected.size() != descriptor.documents || eligible.size() > expected.size() ||
       std::any_of(eligible.begin(), eligible.end(), [&](const auto& unit) { return expected.find(unit) == expected.end(); }))
        reject("invalid compact R4 query, limit or eligibility set");
    const auto normalized = normalized_query(query);
    const auto opened = store.open_active(read, compact_int8_profile(descriptor), bytes_remaining);
    if(!opened) reject("no active compact R4 generation");
    if(required_generation && (opened->generation() != required_generation->id ||
       opened->seal_digest() != required_generation->seal)) throw CompactGenerationMismatch{};
    const auto bindings = read_compact_int8_population(*opened, read, descriptor, expected, bytes_remaining);
    auto params = open_route(*opened, read, descriptor, bytes_remaining);
    const ModernR4StagedRoute route(std::move(params.parameters));
    std::vector<std::uint32_t> posting_scratch;
    const R4OrdinalAdmission admit = [&](std::uint32_t ordinal) {
        return eligible.find(bindings.at(ordinal).unit) != eligible.end();
    };
    const auto routed = route.generate(normalized.values, limits, [&](R4PostingRef address, std::size_t count) {
        const auto found = params.directory.find({address.seed, address.numeric_address});
        if(found == params.directory.end()) reject("missing compact R4 posting identity");
        const auto& posting = found->second;
        const auto payload = opened->read_blocks(read, {{CompactBlockFamily::Membership, posting.ordinal}}, bytes_remaining);
        if(payload[0].size() != count * 4 || digest_bytes(view(payload[0])) != posting.digest)
            reject("wrong compact R4 posting count or directory digest");
        posting_scratch = decode_compact_memberships(view(payload[0]), descriptor.documents);
        return R4PostingView{posting_scratch.data(), posting_scratch.size()};
    }, required_generation ? admit : R4OrdinalAdmission{});
    PersistentR4Result result{routed.status, routed.work, {}};
    if(routed.status == R4ReferenceStatus::BudgetExceeded) return result;

    std::vector<std::uint32_t> admitted;
    for(const auto ordinal : routed.candidates) {
        if(required_generation || admit(ordinal)) admitted.push_back(ordinal);
    }
    if((required_generation && admitted.size() > limit) ||
       (!packed.models && admitted.size() > max_score_code_bytes / compact_int8_dimensions)) {
        result.route_status = R4ReferenceStatus::BudgetExceeded;
        return result;
    }
    std::map<std::uint32_t, ByteBuffer> code_cache; // Requested blocks in this operation only.
    if(packed.models) {
        const auto& models = *packed.models;
        const auto blocks = compact_int8_block_count(descriptor);
        const auto row = [&](std::uint32_t ordinal, bool side) {
            const auto block = ordinal / compact_int8_rows_per_block;
            const auto key = block + (side ? blocks : 0U);
            const auto width = side ? 64U : 96U;
            auto [pos, inserted] = code_cache.try_emplace(key);
            if(inserted) {
                auto bytes = opened->read_blocks(read, {{CompactBlockFamily::DocumentCode, key}}, bytes_remaining);
                pos->second = std::move(bytes.front());
                const auto n = std::min(compact_int8_rows_per_block, descriptor.documents -
                                        compact_int8_rows_per_block * block);
                if(pos->second.size() != n * width) reject("bad packed row extent");
            }
            return ByteView{pos->second.data() + ordinal % compact_int8_rows_per_block * width, width};
        };
        const auto finals = packed.shortlist ? std::min(admitted.size(), packed.shortlist) : admitted.size();
        // Reusing a cached THQ block saves storage reads, not a second scoring pass.
        const auto score_bytes = finals * 160 + (packed.shortlist ? admitted.size() * 96 : 0);
        if(score_bytes > max_score_code_bytes ||
           packed.prepared_bytes < 311296 + (packed.shortlist ? detail::Thq4IntervalAdc::routed_lut_bytes : 0))
            throw CompactByteBudgetExceeded{};
        if(packed.shortlist) {
            const auto lut = models.thq.prepare_routed_byte_lut(normalized.values,
                models.coordinate_profile(), detail::Thq4IntervalAdc::routed_lut_bytes);
            if(!lut) reject("invalid packed prefilter LUT");
            std::vector<ByteView> rows;
            for(const auto ordinal : admitted) rows.push_back(row(ordinal, false));
            const auto costs = models.thq.score_routed_byte_lut(*lut, descriptor.packed->thq, rows, score_bytes);
            if(!costs) reject("invalid packed prefilter input");
            std::vector<std::size_t> order(admitted.size());
            std::iota(order.begin(), order.end(), 0);
            std::sort(order.begin(), order.end(), [&](auto a, auto b) {
                if((*costs)[a] != (*costs)[b]) return (*costs)[a] < (*costs)[b];
                return bindings[admitted[a]].unit < bindings[admitted[b]].unit;
            });
            std::vector<std::uint32_t> selected;
            for(std::size_t i = 0; i < finals; ++i) selected.push_back(admitted[order[i]]);
            admitted = std::move(selected);
        }
        const auto prepared = models.final_model.prepare(normalized.values);
        const auto as_string = [](ByteView bytes) {
            return std::string_view{reinterpret_cast<const char*>(bytes.data), bytes.size};
        };
        for(const auto ordinal : admitted) {
            const auto code = row(ordinal, false);
            const auto side = row(ordinal, true);
            double score = 0;
            prepared.score_batch(descriptor.packed->final_model, as_string(code), as_string(side), &score, 1, 1);
            if(!std::isfinite(score)) reject("nonfinite packed cosine");
            result.provisional_hits.push_back({bindings[ordinal].unit, score});
        }
        std::sort(result.provisional_hits.begin(), result.provisional_hits.end(), [](const auto& a, const auto& b) {
            return a.score != b.score ? a.score > b.score : a.unit < b.unit;
        });
        result.exhaustive_eligible_coverage = result.provisional_hits.size() == eligible.size();
        return result;
    }
    std::vector<SharedInt8Row> candidates;
    for(const auto ordinal : admitted) {
        const auto block = ordinal / compact_int8_rows_per_block;
        auto found = code_cache.find(block);
        if(found == code_cache.end()) {
            auto payload = opened->read_blocks(read, {{CompactBlockFamily::DocumentCode, block}}, bytes_remaining);
            found = code_cache.emplace(block, std::move(payload[0])).first;
        }
        candidates.push_back({bindings[ordinal].unit, compact_int8_code_row(descriptor, block, view(found->second), ordinal)});
    }
    auto ranked = rank_shared_int8(normalized, candidates, limit, max_score_code_bytes);
    if(!ranked) reject("invalid compact R4 scoring input");
    result.provisional_hits = std::move(*ranked);
    result.exhaustive_eligible_coverage = result.provisional_hits.size() == eligible.size();
    return result;
} catch(const CompactByteBudgetExceeded&) {
    return {R4ReferenceStatus::BudgetExceeded, {}, {}};
}

} // namespace agent_memory::mdbx_detail
