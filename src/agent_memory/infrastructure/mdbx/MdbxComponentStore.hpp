#pragma once
#ifndef AGENT_MEMORY_HEADER_INFRASTRUCTURE_MDBX_MDBX_COMPONENT_STORE_HPP_INCLUDED
#define AGENT_MEMORY_HEADER_INFRASTRUCTURE_MDBX_MDBX_COMPONENT_STORE_HPP_INCLUDED

/// \file MdbxComponentStore.hpp
/// \brief MDBX implementation of the tagged component-store contract.

#include <agent_memory/infrastructure/mdbx/MdbxStorageEnvironment.hpp>
#include <agent_memory/storage/ComponentStore.hpp>

#include <memory>
#include <string>
#include <vector>

#if AGENT_MEMORY_HAS_MDBX

namespace agent_memory {

    /// \brief MDBX-backed store keyed physically by `(ComponentKind, KnowledgeUnitId)`.
    class MdbxComponentStore final : public IComponentStore {
    public:
        MdbxComponentStore(
            MdbxStorageEnvironment& environment,
            ComponentTypeRegistry registry,
            std::string table_name = "unit_components"
        );
        ~MdbxComponentStore() override;

        MdbxComponentStore(const MdbxComponentStore&) = delete;
        MdbxComponentStore& operator=(const MdbxComponentStore&) = delete;

        [[nodiscard]] std::optional<TypedComponentValue> find(
            ComponentKind kind,
            const KnowledgeUnitId& unit_id
        ) const override;

        void set(
            ComponentKind kind,
            const KnowledgeUnitId& unit_id,
            TypedComponentValue value
        ) override;

        [[nodiscard]] bool erase(
            ComponentKind kind,
            const KnowledgeUnitId& unit_id
        ) override;

        [[nodiscard]] std::vector<KnowledgeUnitId> list_unit_ids(
            ComponentKind kind
        ) const override;

        /// \brief Adds or replaces one component in the caller-owned transaction.
        void set(
            ComponentKind kind,
            const KnowledgeUnitId& unit_id,
            TypedComponentValue value,
            MdbxMultiTableWriter& writer
        );

        /// \brief Erases one exact component in the caller-owned transaction.
        [[nodiscard]] bool erase(
            ComponentKind kind,
            const KnowledgeUnitId& unit_id,
            MdbxMultiTableWriter& writer
        );

    private:
        class Impl;

        std::unique_ptr<Impl> m_impl;
    };

} // namespace agent_memory

#endif // AGENT_MEMORY_HAS_MDBX

#endif
