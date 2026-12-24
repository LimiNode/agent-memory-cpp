#pragma once
#ifndef AGENT_MEMORY_HEADER_STORAGE_REVISION_ENCODING_INTERNAL_HPP_INCLUDED
#define AGENT_MEMORY_HEADER_STORAGE_REVISION_ENCODING_INTERNAL_HPP_INCLUDED

#include "RevisionInternal.hpp"
#include <agent_memory/domain/RevisionSymbols.hpp>

#include <cstring>
#include <limits>
#include <stdexcept>

namespace agent_memory::revision::detail::encoding {

// The operation witness and durable slot must agree on every identity and
// content field. The reader and DBI grammar stay in the MDBX adapter.
constexpr std::size_t row_limit = 64U * 1024U * 1024U;
// Literal lengths never reach this bit. No extra tag for unmatched strings.
constexpr std::uint32_t reference_bit = 0x80000000U;

inline bool category_field(const Content& c) {
    return c.kind == Kind::Claim && c.role == Role::Property && !c.object
        && std::string_view(c.property).substr(0, axis_prefix.size()) == axis_prefix;
}

inline void require(bool ok) {
    if (!ok) throw std::runtime_error("Invalid or incompatible revision profile");
}

struct Writer {
    std::string bytes;
    // Operation receipts always use the portable, literal encoding.
    const RevisionSymbols* vocabulary = nullptr;

    void number(std::uint64_t n, unsigned width = 8) {
        while (width) {
            --width;
            bytes.push_back(static_cast<char>((n >> (8 * width)) & 255U));
        }
    }

    template<class T> void tag(T value) { number(static_cast<std::uint8_t>(value), 1); }

    void size(std::size_t n) {
        require(n <= row_limit);
        number(n, 4);
    }

    void text(std::string_view s) {
        size(s.size());
        bytes.append(s);
        require(bytes.size() <= row_limit);
    }

    void symbol(SymbolKind kind, std::string_view s, std::size_t prefix = 0) {
        if (vocabulary && s.size() > prefix) {
            if (const auto id = vocabulary->ordinal(kind, s.substr(prefix))) {
                number(reference_bit | id, 4);
                return;
            }
        }
        text(s);
    }

    void property(std::string_view s) {
        if (s.substr(0, axis_prefix.size()) == axis_prefix)
            symbol(SymbolKind::Axis, s, axis_prefix.size());
        else if (s.substr(0, predicate_prefix.size()) == predicate_prefix)
            symbol(SymbolKind::Predicate, s, predicate_prefix.size());
        else text(s);
    }

    void key(const ExternalObjectRef& ref) {
        const auto frame = serialize_external_object_ref_bytes(ref);
        size(frame.size());
        bytes.append(reinterpret_cast<const char*>(frame.data()), frame.size());
    }

    void actor(const ActorRef& a) {
        text(a.allocation_namespace);
        number(a.id.value());
    }

    void target(const Target& t) {
        tag(t.index());
        std::visit([&](const auto& x) {
            using T = std::decay_t<decltype(x)>;
            if constexpr (std::is_same_v<T, EntryRef>) {
                text(x.conversation.allocation_namespace);
                number(x.conversation.id.value());
                number(x.entry.value());
                number(x.revision.value());
            } else if constexpr (std::is_same_v<T, UnitVersion>) {
                text(x.scope.value());
                number(x.id.value());
                number(x.revision);
            } else if constexpr (std::is_same_v<T, ActorRef>) {
                actor(x);
            } else if constexpr (std::is_same_v<T, Version>) {
                number(x.id.value());
                number(x.revision.value());
            } else {
                key(x.key);
                if constexpr (std::is_same_v<T, ExternalRecord>) number(x.revision);
            }
        }, t);
    }

    void endpoint(Endpoint e) {
        tag(e.bound);
        number(static_cast<std::uint64_t>(e.tick));
    }

    void content(const Content& c, bool marker) {
        tag(c.kind);
        target(c.target);
        tag(c.role);
        property(c.property);
        symbol(SymbolKind::Context, c.context);
        if (marker) return;
        tag(c.cardinality);
        tag(c.object.has_value());
        if (c.object) target(*c.object);
        tag(c.account.has_value());
        if (c.account) key(c.account->key);
        tag(c.observed_at.has_value());
        if (c.observed_at) number(static_cast<std::uint64_t>(*c.observed_at));
        endpoint(c.valid.start);
        endpoint(c.valid.end);
        tag(c.valid.point);
        tag(c.valid.precision);
        if (category_field(c)) symbol(SymbolKind::Category, c.text);
        else text(c.text);
        symbol(SymbolKind::EmbeddingRecipe, c.embedding_recipe);
        size(c.embedding.size());
        for (auto v : c.embedding) {
            static_assert(sizeof(float) == 4 && std::numeric_limits<float>::is_iec559);
            std::uint32_t bits;
            std::memcpy(&bits, &v, sizeof(bits));
            number(bits, 4);
        }
        tag(c.artifact.has_value());
        if (c.artifact) text(c.artifact->value());
        tag(c.preserve_source);
        symbol(SymbolKind::AccessLabel, c.access);
        symbol(SymbolKind::Topic, c.topic);
        size(c.alternatives.size());
        for (const auto& group : c.alternatives) {
            size(group.size());
            for (const auto& dependency : group) {
                number(dependency.id.value());
                number(dependency.revision.value());
            }
        }
        tag(c.coverage.has_value());
        if (c.coverage) {
            symbol(SymbolKind::Topic, c.coverage->topic);
            number(c.coverage->sequence);
        }
    }

    void record(const Record& r) {
        number(r.version.revision.value());
        number(r.since.sequence);
        tag(r.decision);
        tag(r.use);
        tag(r.retention);
        tag(r.action);
        number(r.policy);
        if (r.content.coverage) require(!r.coverage_end || r.coverage_end > r.content.coverage->sequence);
        if (r.use < Use::Erased && r.action != Action::PruneProof) {
            actor(r.audit.actor);
            number(static_cast<std::uint64_t>(r.audit.recorded_at.value()));
            number(r.audit.reason, 4);
        }
        content(r.content, r.use >= Use::Erased);
        if (r.content.coverage) number(r.coverage_end);
        if (r.use == Use::Pending) {
            symbol(SymbolKind::AccessLabel, r.content.access);
            tag(r.content.cardinality);
        }
        require(bytes.size() <= row_limit);
    }
};

} // namespace agent_memory::revision::detail::encoding
#endif
