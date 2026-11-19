#pragma once
#ifndef AGENT_MEMORY_HEADER_STORAGE_COMPONENT_STORE_HPP_INCLUDED
#define AGENT_MEMORY_HEADER_STORAGE_COMPONENT_STORE_HPP_INCLUDED

/// \file ComponentStore.hpp
/// \brief Dependency-free contract for tagged operational component storage.

#include <agent_memory/domain/KnowledgeUnit.hpp>

#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <vector>

namespace agent_memory {

    /// \brief Stable application-owned tag for an operational component.
    enum class ComponentKind : std::uint16_t {
        UsageStats = 1,
        Speaker = 2,
        Temporal = 3,
        EmbeddingMeta = 4,
        CompactionMeta = 5,
        ActivationMetadata = 6,
        RuntimeOrigin = 7,
        CausalContext = 8,
        Perspective = 9,
        EpistemicStatus = 10,
        FocusContext = 11,
        TaskPayload = 12,
        DecisionPayload = 13,
        ProcedurePayload = 14,
        TaskState = 15,
        ProcedureState = 16,
        ProcedureStats = 17,
        GlobalIdentity = 18,
        DecisionSelection = 19
    };

    /// \brief Stable descriptor for one persisted component kind.
    struct ComponentTypeDescriptor final {
        ComponentKind kind = ComponentKind::UsageStats;
        std::string type_id;
        std::string codec_id;
        std::uint32_t schema_version = 0;
    };

    /// \brief Encoded component payload with application-owned compatibility identifiers.
    struct TypedComponentValue final {
        std::string type_id;
        std::string codec_id;
        std::uint32_t schema_version = 0;
        std::vector<std::uint8_t> payload;
    };

    /// \brief Fail-closed stable registry for a component-store profile.
    class ComponentTypeRegistry final {
    public:
        explicit ComponentTypeRegistry(std::vector<ComponentTypeDescriptor> descriptors);

        [[nodiscard]] const ComponentTypeDescriptor* find(ComponentKind kind) const noexcept;
        [[nodiscard]] bool accepts(
            ComponentKind kind,
            const TypedComponentValue& value
        ) const noexcept;

    private:
        std::map<ComponentKind, ComponentTypeDescriptor> m_descriptors;
    };

    /// \brief Returns whether a component tag is assigned by the stable registry.
    [[nodiscard]] bool is_valid_component_kind(ComponentKind kind) noexcept;

    /// \brief Returns whether the encoded component value is structurally valid.
    [[nodiscard]] bool is_valid_typed_component_value(
        const TypedComponentValue& value
    ) noexcept;

    /// \brief Dependency-free component persistence contract.
    class IComponentStore {
    public:
        virtual ~IComponentStore();

        [[nodiscard]] virtual std::optional<TypedComponentValue> find(
            ComponentKind kind,
            const KnowledgeUnitId& unit_id
        ) const = 0;

        virtual void set(
            ComponentKind kind,
            const KnowledgeUnitId& unit_id,
            TypedComponentValue value
        ) = 0;

        [[nodiscard]] virtual bool erase(
            ComponentKind kind,
            const KnowledgeUnitId& unit_id
        ) = 0;

        [[nodiscard]] virtual std::vector<KnowledgeUnitId> list_unit_ids(
            ComponentKind kind
        ) const = 0;
    };

} // namespace agent_memory

#endif
