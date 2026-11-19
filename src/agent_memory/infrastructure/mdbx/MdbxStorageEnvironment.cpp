#include "MdbxStorageEnvironment.hpp"

#if AGENT_MEMORY_HAS_MDBX

#include <mdbx_containers/common.hpp>

#include <limits>
#include <stdexcept>
#include <utility>

namespace agent_memory {

    namespace {

        mdbxc::Config make_config(const MdbxStorageEnvironmentOptions& options) {
            if(options.path.empty()) {
                throw std::invalid_argument("MdbxStorageEnvironmentOptions::path must not be empty");
            }
            if(options.max_dbs == 0 || options.max_dbs > std::numeric_limits<unsigned>::max()) {
                throw std::invalid_argument("MdbxStorageEnvironmentOptions::max_dbs is invalid");
            }

            mdbxc::Config config;
            config.pathname = options.path;
            config.max_dbs = static_cast<unsigned>(options.max_dbs);
            config.no_subdir = true;
            config.relative_to_exe = options.relative_to_exe;
            return config;
        }

    } // namespace

    std::shared_ptr<mdbxc::Connection> create_mdbx_storage_connection(
        const MdbxStorageEnvironmentOptions& options
    ) {
        return mdbxc::Connection::create(make_config(options));
    }

#include "MdbxStorageEnvironment.ipp"

    MdbxStorageEnvironment::MdbxStorageEnvironment(MdbxStorageEnvironmentOptions options)
        : m_impl(std::make_unique<Impl>(options)) {}

    MdbxStorageEnvironment::~MdbxStorageEnvironment() = default;

    MdbxMultiTableWriter::MdbxMultiTableWriter(MdbxStorageEnvironment& environment)
        : m_impl(std::make_unique<Impl>(environment)) {}

    MdbxMultiTableWriter::~MdbxMultiTableWriter() = default;

    void MdbxMultiTableWriter::commit() {
        if(m_impl->is_finished) {
            throw std::logic_error("MDBX multi-table writer is already finished");
        }
        m_impl->transaction.commit();
        m_impl->is_finished = true;
    }

    void MdbxMultiTableWriter::rollback() {
        if(m_impl->is_finished) {
            throw std::logic_error("MDBX multi-table writer is already finished");
        }
        m_impl->transaction.rollback();
        m_impl->is_finished = true;
    }

    bool MdbxMultiTableWriter::finished() const noexcept {
        return m_impl->is_finished;
    }

} // namespace agent_memory

#endif // AGENT_MEMORY_HAS_MDBX
