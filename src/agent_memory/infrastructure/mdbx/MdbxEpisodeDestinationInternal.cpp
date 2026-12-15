#include "MdbxEpisodeDestinationInternal.hpp"

#include <agent_memory/domain/Sha256.hpp>

namespace agent_memory::experimental::episode_detail {
namespace {

std::string hex(const Digest& bytes) {
    constexpr char alphabet[] = "0123456789abcdef";
    std::string result;
    result.reserve(bytes.size() * 2U);
    for (const auto byte : bytes) {
        result.push_back(alphabet[byte >> 4U]);
        result.push_back(alphabet[byte & 15U]);
    }
    return result;
}

std::string key(const Recipe& recipe, KnowledgeUnitId unit) {
    return std::string(recipe.publication_namespace) + std::to_string(unit.value());
}

template<class Options>
Options options(const std::shared_ptr<MdbxStorageContext>& context, const std::string& prefix) {
    if (!context || prefix.empty() || prefix.size() > 32 || !std::all_of(prefix.begin(), prefix.end(), [](char c) {
        return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_';
    })) throw std::invalid_argument("episode memory requires isolated context and exact prefix");
    Options result;
    result.context = context;
    result.table_prefix = prefix;
    return result;
}

} // namespace

ByteView BindingReader::take(std::size_t count) {
    if (count > bytes.size() - cursor) throw std::invalid_argument("short episode binding");
    const ByteView part{bytes.empty() ? nullptr : bytes.data() + cursor, count};
    cursor += count;
    return part;
}

std::uint64_t BindingReader::take_number() {
    std::uint64_t result = 0;
    const auto part = take(8);
    for (unsigned i = 0; i < 8; ++i) result = (result << 8U) | part.data[i];
    return result;
}

std::string BindingReader::take_field(std::size_t limit) {
    const auto size = take_number();
    if (size > limit) throw std::invalid_argument("oversized episode binding");
    const auto part = take(static_cast<std::size_t>(size));
    return part.size ? std::string(reinterpret_cast<const char*>(part.data), part.size) : std::string{};
}

void number(ByteBuffer& out, std::uint64_t value) {
    for (unsigned shift = 64; shift != 0; shift -= 8)
        out.push_back(static_cast<std::uint8_t>(value >> (shift - 8)));
}

void field(ByteBuffer& out, std::string_view text) {
    number(out, text.size());
    out.insert(out.end(), text.begin(), text.end());
}

void field(ByteBuffer& out, ByteView bytes) {
    number(out, bytes.size);
    if (bytes.size) out.insert(out.end(), bytes.data, bytes.data + bytes.size);
}

Digest digest(ByteView bytes) {
    return sha256({bytes.size ? reinterpret_cast<const char*>(bytes.data) : "", bytes.size});
}

Digest identity(const ScopeId& scope, std::string_view body, const DerivedDirectEvidence& evidence) {
    ByteBuffer frame;
    field(frame, scope.value());
    field(frame, evidence.recipe_id);
    field(frame, body);
    number(frame, evidence.ordered_inputs.size());
    for (const auto& input : evidence.ordered_inputs) {
        field(frame, input.source_profile);
        field(frame, {input.binding.data(), input.binding.size()});
        frame.insert(frame.end(), input.evidence_sha256.begin(), input.evidence_sha256.end());
    }
    return digest({frame.data(), frame.size()});
}

ContentHash short_hash(const Digest& bytes) {
    ContentHash result;
    std::copy_n(bytes.begin(), result.bytes.size(), result.bytes.begin());
    return result;
}

bool same_input(const DerivedDirectInput& lhs, const DerivedDirectInput& rhs) {
    return lhs.source_profile == rhs.source_profile && lhs.binding == rhs.binding &&
        lhs.evidence_sha256 == rhs.evidence_sha256;
}

EpisodeDestination::EpisodeDestination(std::shared_ptr<MdbxStorageContext> storage, const std::string& prefix,
    WriteProbe probe)
    : m_context(std::move(storage)), m_units(options<MdbxKnowledgeUnitTypedStoreOptions>(m_context, prefix)),
      m_projections(options<MdbxProjectionStoreOptions>(m_context, prefix)),
      m_publications([this, &prefix, probe] {
          auto config = options<MdbxDerivedPublicationStoreOptions>(m_context, prefix);
          if (probe) config.fault_injector = [probe](MdbxDerivedPublicationFaultPoint point) {
              probe(point == MdbxDerivedPublicationFaultPoint::AfterBodyWrite ? WriteStage::Body : WriteStage::Manifest);
          };
          return config;
      }()), m_probe(probe) {}

KnowledgeUnitId EpisodeDestination::publish(const Recipe& recipe, const ScopeId& scope, std::string body,
    DerivedDirectEvidence evidence, std::uint64_t generation, const Digest* selection) {
    const auto fingerprint = identity(scope, body, evidence);
    const auto stamp = hex(fingerprint);
    KnowledgeUnitCreateRequest unit;
    unit.kind = recipe.kind;
    unit.scope_id = scope;
    unit.primary_text = body;
    unit.content_hash = short_hash(selection ? *selection : fingerprint);
    unit.content_hash_recipe_version = 1;
    return m_units.create_or_get_and_complete(std::move(unit),
        [&](const KnowledgeUnitEnvelope& stored, mdbxc::Transaction& txn) {
            if (stored.primary_text != body || stored.revision != 1 ||
                stored.lifecycle_state != KnowledgeUnitLifecycleState::Active)
                throw std::invalid_argument("episode unit collision, changed revision or inactive unit");

            if (m_probe) m_probe(WriteStage::Unit);
            SearchProjection projection;
            projection.scope_id = scope;
            projection.unit_id = stored.id;
            projection.kind = ProjectionKind::Summary;
            projection.version = {stored.revision, 1, generation, stamp};
            projection.body = body;
            m_projections.put_with_transaction(std::move(projection), &txn);
            if (m_probe) m_probe(WriteStage::Projection);

            DerivedPublicationRequest request;
            request.scope_id = scope;
            request.publication_id = key(recipe, stored.id);
            request.kind = ProjectionKind::Summary;
            request.output_revision = stored.revision;
            request.body = std::move(body);
            request.generation = generation;
            request.dependency_frontier = stamp;
            request.direct_evidence = std::move(evidence);
            m_publications.publish_with_transaction(std::move(request), &txn);
            if (m_probe) m_probe(WriteStage::Marker);
        }).id;
}

StoredEpisodeRead EpisodeDestination::read(const Recipe& recipe, const ScopeId& scope, KnowledgeUnitId id,
    mdbx_detail::DestinationReadBudget& remaining, bool selection_keyed) const {
    auto txn = m_context->connection()->transaction(mdbxc::TransactionMode::READ_ONLY);
    auto publication = mdbx_detail::BoundedDestinationReadAccess::publication(
        m_publications, scope, key(recipe, id), txn, remaining);
    if (publication.status == DerivedPublicationReadStatus::ScopeMismatch) return {EpisodeReadStatus::Denied, {}};
    if (publication.status == DerivedPublicationReadStatus::NotFound) return {EpisodeReadStatus::NotFound, {}};
    if (publication.status != DerivedPublicationReadStatus::StoredMatch || !publication.publication) return {};
    const auto projection = mdbx_detail::BoundedDestinationReadAccess::projection(
        m_projections, scope, id, ProjectionKind::Summary, 1, txn, 2048, remaining);
    const auto unit = mdbx_detail::BoundedDestinationReadAccess::unit(m_units, id, txn, remaining);
    txn.commit();

    auto& request = publication.publication->request;
    const auto& evidence = request.direct_evidence;
    if (!evidence || evidence->recipe_id != recipe.id || evidence->ordered_inputs.size() < recipe.min_inputs ||
        evidence->ordered_inputs.size() > recipe.max_inputs ||
        (evidence->ordered_inputs.size() - recipe.min_inputs) % recipe.input_stride ||
        request.kind != ProjectionKind::Summary || request.body.empty() || request.body.size() > kMaxBody) return {};
    const auto fingerprint = identity(scope, request.body, *evidence);
    const auto& stamp = request.dependency_frontier;
    // A verified publication commits to all of these rows, even on a historical read.
    if (!unit || !projection || unit->scope_id != scope || unit->kind != recipe.kind ||
        request.output_revision != 1 || stamp != hex(fingerprint) || projection->body != request.body ||
        projection->version.unit_revision_at_build != request.output_revision ||
        projection->version.derivation_generation != request.generation ||
        projection->version.derivation_fingerprint != stamp) return {};
    if (unit->revision != request.output_revision || unit->lifecycle_state != KnowledgeUnitLifecycleState::Active)
        return {EpisodeReadStatus::Stale, {}};
    if (unit->primary_text != request.body || (!selection_keyed && unit->content_hash != short_hash(fingerprint)))
        return {};
    return {EpisodeReadStatus::Historical, StoredEpisode{std::move(request), unit->content_hash}};
}

} // namespace agent_memory::experimental::episode_detail
