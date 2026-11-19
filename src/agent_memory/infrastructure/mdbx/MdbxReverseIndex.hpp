#pragma once
#ifndef AGENT_MEMORY_HEADER_INFRASTRUCTURE_MDBX_MDBX_REVERSE_INDEX_HPP_INCLUDED
#define AGENT_MEMORY_HEADER_INFRASTRUCTURE_MDBX_MDBX_REVERSE_INDEX_HPP_INCLUDED

/// \file MdbxReverseIndex.hpp
/// \brief Application-local DUPSORT reverse-index adapter.

#include <agent_memory/domain/KnowledgeUnit.hpp>
#include <agent_memory/infrastructure/mdbx/MdbxStorageEnvironment.hpp>

#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#if AGENT_MEMORY_HAS_MDBX

namespace agent_memory {

    /// \brief One-way mapping from a canonical opaque key to knowledge-unit ids.
    class MdbxReverseIndex final {
    public:
        MdbxReverseIndex(
            MdbxStorageEnvironment& environment,
            std::string table_name
        );
        ~MdbxReverseIndex();

        MdbxReverseIndex(const MdbxReverseIndex&) = delete;
        MdbxReverseIndex& operator=(const MdbxReverseIndex&) = delete;

        /// \brief Adds a posting when absent in the caller-owned transaction.
        /// \return True when a new posting was inserted.
        [[nodiscard]] bool add(
            const std::vector<std::uint8_t>& inverted_key,
            KnowledgeUnitId unit_id,
            MdbxMultiTableWriter& writer
        );

        /// \brief Removes the exact posting in the caller-owned transaction.
        /// \return True when one or more matching postings were removed.
        [[nodiscard]] bool remove(
            const std::vector<std::uint8_t>& inverted_key,
            KnowledgeUnitId unit_id,
            MdbxMultiTableWriter& writer
        );

        /// \brief Returns postings for one exact canonical key.
        [[nodiscard]] std::vector<KnowledgeUnitId> find(
            const std::vector<std::uint8_t>& inverted_key
        ) const;

        /// \brief Removes all postings for a unit by a maintenance scan.
        /// \return Number of removed postings.
        [[nodiscard]] std::size_t remove_all_for(
            KnowledgeUnitId unit_id,
            MdbxMultiTableWriter& writer
        );

    private:
        class Impl;

        std::unique_ptr<Impl> m_impl;
    };

} // namespace agent_memory

#endif // AGENT_MEMORY_HAS_MDBX

#endif
