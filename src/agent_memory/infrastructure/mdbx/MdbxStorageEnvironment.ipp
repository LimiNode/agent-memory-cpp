std::shared_ptr<mdbxc::Connection> create_mdbx_storage_connection(
    const MdbxStorageEnvironmentOptions& options
);

class MdbxStorageEnvironment::Impl final {
public:
    explicit Impl(const MdbxStorageEnvironmentOptions& options)
        : connection(create_mdbx_storage_connection(options)) {}

    std::shared_ptr<mdbxc::Connection> connection;
};

class MdbxMultiTableWriter::Impl final {
public:
    explicit Impl(MdbxStorageEnvironment& environment_value)
        : environment(&environment_value)
        , transaction(environment_value.m_impl->connection->transaction(
            mdbxc::TransactionMode::WRITABLE
        )) {}

    MdbxStorageEnvironment* environment;
    mdbxc::Transaction transaction;
    bool is_finished = false;
};
