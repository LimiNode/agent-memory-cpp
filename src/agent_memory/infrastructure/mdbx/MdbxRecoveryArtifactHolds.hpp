#pragma once
#ifndef AGENT_MEMORY_HEADER_INFRASTRUCTURE_MDBX_MDBX_RECOVERY_ARTIFACT_HOLDS_HPP_INCLUDED
#define AGENT_MEMORY_HEADER_INFRASTRUCTURE_MDBX_MDBX_RECOVERY_ARTIFACT_HOLDS_HPP_INCLUDED

/// \file MdbxRecoveryArtifactHolds.hpp
/// \brief Experimental publication and retention holds over the Raw catalog.

#include <agent_memory/infrastructure/mdbx/MdbxArtifactCatalog.hpp>
#include <agent_memory/domain/ExternalObjectRef.hpp>

#if AGENT_MEMORY_HAS_MDBX
#include <array>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace agent_memory {

enum class RecoveryHoldStatus : std::uint8_t {
    Ok,
    InvalidArgument,
    VerificationBudgetExceeded,
    NotFound,
    Conflict,
    Corrupt,
    Capacity,
    Indeterminate,
    Unavailable
};

enum class RecoveryHoldOpenMode : std::uint8_t { CreateOnly, ExistingOnly };
enum class RecoveryPublicationState : std::uint8_t { Pending, Finalized };
enum class RecoveryHoldState : std::uint8_t { Pending, Active, Released };

struct RecoveryArtifactPublication final {
    ArtifactBindingId binding_id;
    SourceRevisionId source_revision_id;
    ArtifactId artifact_id;
    BlobDigest digest;
    std::uint64_t size_bytes = 0;
    RecoveryPublicationState state = RecoveryPublicationState::Pending;
    std::uint64_t revision = 0;
};

struct RecoveryArtifactHoldRef final {
    ArtifactBindingId binding_id;
    std::string scope;
    std::string obligation;
};

struct RecoveryArtifactHold final {
    RecoveryArtifactHoldRef ref;
    RecoveryHoldState state = RecoveryHoldState::Pending;
    std::uint64_t reservation_revision = 0;
    std::uint64_t release_revision = 0;
    std::string release_receipt;
};

struct RecoveryArtifactHoldResult final {
    RecoveryHoldStatus status = RecoveryHoldStatus::Unavailable;
    std::optional<RecoveryArtifactPublication> publication;
    std::optional<RecoveryArtifactHold> hold;
    std::string diagnostic;
};

struct RecoveryArtifactCollectionResult final {
    RecoveryHoldStatus status = RecoveryHoldStatus::Unavailable;
    std::vector<RecoveryArtifactPublication> unheld_publications;
    std::string diagnostic;
};

/// The trusted host validates evidence semantics and authorization for the exact
/// publication and obligation. No verification callback means release is denied.
using RecoveryArtifactReleaseVerifier = std::function<bool(
    const RecoveryArtifactPublication&, const RecoveryArtifactHoldRef&, std::string_view)>;

struct RecoveryArtifactHoldOptions final {
    ExternalObjectRef logical_catalog;
    std::array<std::uint8_t, 16> catalog_incarnation{};
    RecoveryArtifactReleaseVerifier verify_release;
    std::uint64_t max_publications = 4096;
    std::uint64_t max_holds = 16384;
    std::uint64_t max_pending_holds = 4096;
    std::uint64_t max_metadata_bytes = 64U * 1024U * 1024U;
    std::uint64_t max_object_bytes = 64U * 1024U * 1024U;
};

class MdbxRecoveryArtifactHolds final {
public:
    /// The catalog must outlive the overlay and all of its operations.
    explicit MdbxRecoveryArtifactHolds(
        MdbxArtifactCatalog& catalog,
        RecoveryArtifactHoldOptions options,
        RecoveryHoldOpenMode mode);
    ~MdbxRecoveryArtifactHolds();
    MdbxRecoveryArtifactHolds(const MdbxRecoveryArtifactHolds&) = delete;
    MdbxRecoveryArtifactHolds& operator=(const MdbxRecoveryArtifactHolds&) = delete;

    /// Commits the host's exact binding tuple and pending hold before ingest.
    [[nodiscard]] RecoveryArtifactHoldResult reserve(
        const RecoveryArtifactHoldRef& ref,
        const SourceRevisionId& source_revision_id,
        const BlobDigest& digest,
        std::uint64_t size_bytes);
    /// Verifies the exact catalog size and digest without materializing the body,
    /// then atomically finalizes the publication and hold. Zero verification
    /// budget can verify only a physically present, digest-verified empty body.
    [[nodiscard]] RecoveryArtifactHoldResult finalize(
        const RecoveryArtifactHoldRef& ref,
        std::uint64_t verification_budget_bytes);
    [[nodiscard]] RecoveryArtifactHoldResult read(
        const RecoveryArtifactHoldRef& ref) const;
    /// Releases only this obligation with a trusted host-validated receipt.
    [[nodiscard]] RecoveryArtifactHoldResult release(
        const RecoveryArtifactHoldRef& ref,
        std::string release_receipt);
    /// Bounded overlay-only view; absence of a hold is not a GC decision.
    [[nodiscard]] RecoveryArtifactCollectionResult report_unheld(
        std::uint64_t max_rows, std::uint64_t max_bytes) const;

private:
    class Impl;
    std::unique_ptr<Impl> m_impl;
};

} // namespace agent_memory
#endif

#endif // AGENT_MEMORY_HEADER_INFRASTRUCTURE_MDBX_MDBX_RECOVERY_ARTIFACT_HOLDS_HPP_INCLUDED
