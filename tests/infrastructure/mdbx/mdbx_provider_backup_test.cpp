#include <mdbx_containers/KeyValueTable.hpp>
#include <mdbx_containers/common.hpp>

#include <cstdint>
#include <exception>
#include <iostream>
#include <map>
#include <stdexcept>
#include <string>

namespace {

using Rows = std::map<std::uint64_t, std::string>;
using Table = mdbxc::KeyValueTable<std::uint64_t, std::string>;

Rows expected_rows() {
    return {{1, "first"}, {2, "second"}, {3, std::string(8192, 'x')}};
}

void write_copies() {
    mdbxc::Config config;
    config.pathname = "source.mdbx";
    auto connection = mdbxc::Connection::create(config);
    Table records(connection, "records");
    Table frontier(connection, "frontier");
    for(const auto& row : expected_rows())
        records.insert_or_assign(row.first, row.second);
    frontier.insert_or_assign(1, "before");

    mdbxc::BackupOptions options;
    options.mode = mdbxc::BackupMode::Normal;
    connection->backup_to("normal.mdbx", options);
    options.mode = mdbxc::BackupMode::Compact;
    connection->backup_to("compact.mdbx", options);

    // A copy must reflect its original cut, not the next commit.
    records.insert_or_assign(1, "later");
    frontier.insert_or_assign(1, "after");
}

void verify(const std::string& path, bool source) {
    mdbxc::Config config;
    config.pathname = path;
    config.read_only = true;
    auto connection = mdbxc::Connection::create(config);
    Table records(connection, "records");
    Table frontier(connection, "frontier");
    auto expected = expected_rows();
    if(source) expected.at(1) = "later";
    const Rows marker{{1, source ? "after" : "before"}};
    if(records.retrieve_all() != expected || frontier.retrieve_all() != marker)
        throw std::runtime_error("unexpected record or frontier after reopen");
}

} // namespace

int main(int argc, char** argv) try {
    if(argc != 2) throw std::invalid_argument("expected write, source, compact or normal");
    const std::string mode = argv[1];
    if(mode == "write") write_copies();
    else if(mode == "source" || mode == "compact" || mode == "normal")
        verify(mode + ".mdbx", mode == "source");
    else throw std::invalid_argument("unsupported operation");
    return 0;
} catch(const std::exception& error) {
    std::cerr << "MDBX provider backup (" << (argc == 2 ? argv[1] : "?")
              << "): " << error.what() << '\n';
    return 1;
}
