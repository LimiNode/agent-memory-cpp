#include "MdbxRevisionView.hpp"

#if AGENT_MEMORY_HAS_MDBX

#include "MdbxCurrentDerivedPublicationReader.hpp"
#include "MdbxDerivedPublicationStore.hpp"
#include "MdbxResourceFrontierSnapshot.hpp"
#include <agent_memory/domain/Sha256.hpp>
#include <agent_memory/storage/RevisionInternal.hpp>

#include <algorithm>
#include <array>
#include <stdexcept>
#include <utility>

namespace agent_memory::revision {
namespace {

using Selection = std::vector<std::size_t>;

ViewResult refuse(Status status) {
    ViewResult result;
    result.page.status = status;
    return result;
}

bool valid(const Page& page, const Selection& selection) {
    std::array<bool, 64> seen{};
    if (selection.size() > page.hits.size()) return false;
    bool demoted = false;
    for (auto index : selection) {
        if (index >= page.hits.size() || index >= seen.size() || seen[index]) return false;
        seen[index] = true;
        if (page.hits[index].finding.record.use == Use::Demoted) demoted = true;
        else if (demoted) return false;
    }
    return true;
}

std::string encode(const Selection& selection) {
    std::string body = "R1V1";
    for (auto index : selection) body.push_back(static_cast<char>(index + 1));
    return body;
}

// The selector sees only immutable records in this exact order, never
// request text or mutable scores. Its version identifies its full policy.
std::string cache_key(const detail::ProjectionRead& trace, const Access& access,
                      const std::string& recipe, const std::string& frontier, const Page& page) {
    Sha256Accumulator digest;
    auto number = [&](std::uint64_t n) {
        char bytes[8];
        for (auto& byte : bytes) {
            byte = static_cast<char>(n & 255U);
            n >>= 8;
        }
        digest.update({bytes, sizeof(bytes)});
    };
    auto field = [&](std::string_view value) {
        number(value.size());
        digest.update(value);
    };
    auto version = [&](const Version& v) {
        number(v.id.value());
        number(v.revision.value());
    };
    auto proof = [&](const Proof& values) {
        number(values.size());
        for (const auto& v : values) version(v);
    };
    field("revision-selection/v1");
    field(trace.cut.space.instance);
    field(trace.cut.space.scope.value());
    number(trace.cut.sequence);
    number(static_cast<std::uint64_t>(trace.valid_at));
    field(access.audience);
    number(access.generation);
    number(static_cast<bool>(access.allows_conversation));
    field(recipe);
    field(frontier);
    proof(page.planner_inputs);
    number(page.hits.size());
    for (const auto& hit : page.hits) {
        version(hit.finding.record.version);
        proof(hit.finding.grounds);
        proof(hit.via);
    }
    std::string key = "r1-selection:";
    static constexpr char hex[] = "0123456789abcdef";
    for (auto byte : digest.finish()) {
        key += hex[byte >> 4];
        key += hex[byte & 15];
    }
    return key;
}

bool decode(const DerivedPublication& publication, const std::string& key, const std::string& frontier,
            const detail::ProjectionRead& trace, const Page& page, Selection& selection) {
    const auto& r = publication.request;
    if (!publication.fenced_admission || r.kind != ProjectionKind::Summary
        || r.publication_id != key || r.scope_id != trace.cut.space.scope
        || r.output_revision != 1 || r.generation != trace.cut.sequence
        || r.dependency_frontier != frontier + "|" + key || r.body.compare(0, 4, "R1V1") != 0
        || r.body.size() > 68 || r.inputs.size() != trace.units.size()) return false;
    auto input = r.inputs.begin();
    for (const auto& unit : trace.units) {
        if (input->unit_id != unit.second.id || input->unit_revision != unit.second.revision)
            return false;
        ++input;
    }
    for (std::size_t i = 4; i < r.body.size(); ++i) {
        const auto position = static_cast<unsigned char>(r.body[i]);
        if (position == 0) return false;
        selection.push_back(position - 1);
    }
    return valid(page, selection);
}

} // namespace

MdbxRevisionView::MdbxRevisionView(std::shared_ptr<MdbxStorageContext> context, std::string prefix)
    : m_context(std::move(context)), m_prefix(std::move(prefix)) {
    if (!m_context || m_prefix.empty()) throw std::invalid_argument("Missing Unit namespace");
}

ViewResult MdbxRevisionView::deliver(const RevisionStore& store, const Prepared& prepared,
                                     const Access& access, const ViewRecipe& recipe) const {
    return select_page(store, prepared, access, recipe, nullptr);
}

ViewResult MdbxRevisionView::select_page(const RevisionStore& store, const Prepared& prepared,
                                         const Access& access, const ViewRecipe& recipe,
                                         Selection* selection) const {
    if (recipe.mode > ViewMode::Materialize || (recipe.mode != ViewMode::Flat
        && (recipe.id.empty() || recipe.id.size() > 256))) return refuse(Status::Invalid);
    detail::ProjectionRead trace;
    trace.max_units = std::min(recipe.max_units, kMdbxResourceFrontierMaxInputs);
    auto page = trace.run(store, prepared, access);
    if (page.status != Status::Ok) return refuse(page.status);
    if (trace.conflicting_versions) return refuse(Status::Stale);
    const auto& scope = trace.cut.space.scope;
    auto finish = [&](ViewSource source, const Selection* positions = nullptr,
                      std::string key = {}) {
        if (!(store.cut() == trace.cut)) return refuse(Status::Stale);
        Proof retrieved;
        for (const auto& hit : page.hits) retrieved.push_back(hit.finding.record.version);
        if (positions) {
            if (selection) *selection = *positions;
            std::vector<Hit> selected;
            for (auto index : *positions) selected.push_back(std::move(page.hits[index]));
            page.hits = std::move(selected);
        }
        return ViewResult{std::move(page), source, std::move(retrieved), std::move(key)};
    };
    if (trace.units.empty()) return finish(ViewSource::Flat);
    std::vector<UnitVersion> units;
    for (const auto& pair : trace.units) units.push_back(pair.second);
    MdbxResourceFrontierSnapshotReader reader(m_context, m_prefix);
    auto current = reader.read_units(scope, units);
    if (!current.snapshot) return refuse(Status::Unavailable);
    auto& snapshot = *current.snapshot;
    snapshot.read_transaction_owner.reset();
    if (recipe.mode == ViewMode::Flat || page.hits.empty() || page.hits.size() > 64)
        return finish(ViewSource::Flat);

    const auto frontier = snapshot.identity_token();
    const auto key = cache_key(trace, access, recipe.id, frontier, page);
    if (recipe.mode != ViewMode::Lazy) {
        const auto row = MdbxCurrentDerivedPublicationReader(m_context, m_prefix).read_current(scope, key);
        if (row.status == MdbxCurrentDerivedPublicationStatus::Current && row.publication) {
            Selection positions;
            if (!decode(*row.publication, key, frontier, trace, page, positions))
                return refuse(Status::Unavailable);
            return finish(ViewSource::Cached, &positions, key);
        }
        if (row.status != MdbxCurrentDerivedPublicationStatus::NotFound)
            return refuse(Status::Unavailable);
        if (recipe.mode == ViewMode::Cached) return finish(ViewSource::Flat);
    }

    if (!recipe.select) return refuse(Status::Invalid);
    if (!(store.cut() == trace.cut)) return refuse(Status::Stale);
    ViewRecipe::Records records;
    for (const auto& hit : page.hits) records.push_back(std::cref(hit.finding.record));
    const auto positions = recipe.select(records);
    if (positions && !valid(page, *positions)) return refuse(Status::Invalid);
    if (!(store.cut() == trace.cut)) return refuse(Status::Stale);
    if (!positions || recipe.mode == ViewMode::Lazy) {
        auto check = reader.read_units(scope, units);
        if (!check.snapshot || check.snapshot->identity_token() != frontier)
            return refuse(Status::Stale);
        check.snapshot->read_transaction_owner.reset();
        if (!positions) return finish(ViewSource::Flat);
        return finish(ViewSource::Computed, &*positions);
    }

    MdbxDerivedPublicationStoreOptions options;
    options.context = m_context;
    options.table_prefix = m_prefix;
    MdbxDerivedPublicationStore publications(std::move(options));
    const auto published = publications.publish_fenced(snapshot,
        {key, ProjectionKind::Summary, 1, encode(*positions), trace.cut.sequence, key});
    if (published.status == MdbxFencedDerivedPublicationStatus::FenceRejected)
        return refuse(Status::Stale);
    if (published.status != MdbxFencedDerivedPublicationStatus::Published)
        return refuse(Status::Unavailable);
    return finish(ViewSource::Published, &*positions, key);
}

Context MdbxRevisionView::context(const RevisionStore& store, const Prepared& prepared, const Access& access,
                                  const ViewRecipe& recipe, std::size_t max_bytes) const {
    Selection positions;
    auto result = select_page(store, prepared, access, recipe, &positions);
    auto context = detail::compose_context(std::move(result.page), max_bytes);
    if (context.status == Status::Ok) {
        // Selection changes page order, but retrieved describes the original page.
        if (!positions.empty()) {
            for (auto& slice : context.slices)
                slice.retrieved_index = positions[slice.retrieved_index];
        }
        context.retrieved = std::move(result.retrieved);
    }
    return context;
}

} // namespace agent_memory::revision

#endif
