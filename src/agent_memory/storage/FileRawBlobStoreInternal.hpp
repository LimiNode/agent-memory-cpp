#pragma once
#ifndef AGENT_MEMORY_HEADER_STORAGE_FILE_RAW_BLOB_STORE_INTERNAL_HPP_INCLUDED
#define AGENT_MEMORY_HEADER_STORAGE_FILE_RAW_BLOB_STORE_INTERNAL_HPP_INCLUDED

#include "FileRawBlobStore.hpp"

namespace agent_memory::detail {

struct RawBlobVerificationWork final {
    bool opened = false;
    std::uint64_t bytes_read = 0;
};

struct RawBlobVerificationAccess final {
    // expected_size is both the catalog length to verify and the maximum
    // physical bytes reserved by the caller for this object.
    [[nodiscard]] static RawBlobBytesReadResult read_expected_size(
        const FileRawBlobStore& store,
        const ArtifactId& artifact_id,
        std::uint64_t offset,
        std::uint64_t length,
        std::uint64_t expected_size,
        RawBlobVerificationWork& work);

    [[nodiscard]] static RawBlobReadResult read_full_expected_size(
        const FileRawBlobStore& store,
        const ArtifactId& artifact_id,
        std::uint64_t expected_size);
};

} // namespace agent_memory::detail

#endif
