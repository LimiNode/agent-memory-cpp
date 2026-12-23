// Synthetic append-only experiment. Two already-open ordinary tables.
// No application schema or production serving path is modified here.
#include <mdbx_containers/KeyValueTable.hpp>

#include <cstdint>
#include <iostream>
#include <stdexcept>
#include <string>

using Rows = mdbxc::KeyValueTable<std::uint64_t, std::string>;

void emit(const char* tag, const Rows& rows, const mdbxc::Transaction& read) {
    const auto count = rows.count(read);
    for (std::uint64_t i = 1; i <= count; ++i) {
        const auto row = rows.find(i, read);
        if (!row) throw std::runtime_error("hole in sequence");
        std::cout << tag << '\t' << *row << '\n';
    }
}

int main(int argc, char** argv) try {
    if (argc != 5) throw std::runtime_error("mode path expected-rows expected-deltas");
    const std::string mode(argv[1]);
    mdbxc::Config config;
    config.pathname = argv[2];
    config.max_dbs = 4;
    auto conn = mdbxc::Connection::create(config);
    Rows log(conn, "lab_log");
    Rows postings(conn, "lab_deltas");
    auto tx = conn->transaction(mode == "read" ? mdbxc::TransactionMode::READ_ONLY :
                                                 mdbxc::TransactionMode::WRITABLE);
    std::uint64_t left = log.count(tx);
    std::uint64_t right = postings.count(tx);
    if (left != std::stoull(argv[3]) || right != std::stoull(argv[4])) {
        throw std::runtime_error("stale expected counts");
    }
    if (mode == "read") {
        emit("L", log, tx);
        emit("P", postings, tx);
        return 0;
    }
    if (mode != "append" && mode != "abort") throw std::runtime_error("bad mode");
    std::string line;
    while (std::getline(std::cin, line)) {
        if (line.size() <= 2 || line[1] != '\t' || (line[0] != 'L' && line[0] != 'P')) {
            throw std::runtime_error("malformed fixture");
        }
        auto& table = line[0] == 'L' ? log : postings;
        auto& cursor = line[0] == 'L' ? left : right;
        if (!table.insert(++cursor, line.substr(2), tx) || table.find(cursor, tx) != line.substr(2)) {
            throw std::runtime_error("append or readback");
        }
    }
    if (std::cin.bad()) throw std::runtime_error("input failure");
    if (mode == "append") tx.commit();
    else tx.rollback();
    return 0;
} catch (const std::exception& e) {
    std::cerr << e.what() << '\n';
    return 1;
}
