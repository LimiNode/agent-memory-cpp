#pragma once
#ifndef AGENT_MEMORY_HEADER_TOOLS_SEARCH_SERVING_SCREEN_STORAGE_HPP_INCLUDED
#define AGENT_MEMORY_HEADER_TOOLS_SEARCH_SERVING_SCREEN_STORAGE_HPP_INCLUDED

#include "screen.hpp"

#include <agent_memory/domain/Sha256.hpp>
#include <agent_memory/index/PackedLsq32ScorerInternal.hpp>
#include <agent_memory/index/Thq4IntervalAdcInternal.hpp>
#include <mdbx_containers/KeyValueTable.hpp>

#include <memory>
#include <optional>
#include <unordered_map>

namespace screen {
using Adc = agent_memory::detail::Thq4IntervalAdc;
using Table = mdbxc::KeyValueTable<std::string, std::string>;
using Tx = mdbxc::Transaction;
using TxMode = mdbxc::TransactionMode;
enum Column { Fp, I8, Thq, Lsq };
constexpr std::array<std::size_t, 4> stride{fp_bytes, i8_bytes, thq_bytes, 132};

inline std::string key(Id id) {
    std::string bytes(4, '\0');
    for (unsigned j = 0; j < 4; ++j) bytes[j] = static_cast<char>(id >> (24-8*j));
    return bytes;
}

struct Meter {
    std::size_t bytes = 0, records = 0, copied = 0, decoded = 0;
#if AGENT_MEMORY_SCREEN_BORROWED
    mdbxc::ReadBudget budget{mdbxc::ReadLimits{4096, 32u<<20, 8000000,
                                                std::size_t{16}<<30, 8200000}};
#endif
};

struct Store {
    Id n;
    std::array<Id, 4> block;
    std::shared_ptr<mdbxc::Connection> conn;
    std::array<std::unique_ptr<Table>, 4> cols;
    std::unique_ptr<agent_memory::detail::PackedLsq32Model> model;
    std::unique_ptr<Table> words, meta;
    std::array<Bytes, 4> ram;
    Vector resident;
    std::unordered_map<std::string, std::string> lex;
    std::string expected;
    bool owning;

    Store(Id rows, Id pack, bool copy)
        : n(rows), block{pack, 32, 128, 128}, owning(copy) {
        require(n && n <= 2000000 && pack && pack <= 256, "fixture extent");
    }
    void open(const fs::path& dir, int page, TxMode access, bool readahead = true) {
        if (dir.empty()) return;
        require(page == 256 || page == 4096, "unqualified page size");
        mdbxc::Config config;
        config.pathname = (dir/"data.mdb").string();
        config.relative_to_exe = false;
        config.no_subdir = true;
        // Opening table handles on a writable connection can itself
        // commit, even if every subsequent query uses a read pin.
        config.read_only = access == TxMode::READ_ONLY;
        config.page_size = page;
        config.readahead = readahead;
        config.size_upper = std::int64_t{5}<<30;
        config.max_dbs = 8;
        conn = mdbxc::Connection::create(config);
        for (auto col : {Fp, I8, Thq})
            cols[col] = std::make_unique<Table>(conn, "col"+std::to_string(col));
        if (model) cols[Lsq] = std::make_unique<Table>(conn, "col3");
        words = std::make_unique<Table>(conn, "words");
        meta = std::make_unique<Table>(conn, "fixture");
    }

    template<class F>
    void pinned(Meter& meter, F&& call) const {
        if (!conn) { call(nullptr); return; }
        auto tx = conn->transaction(TxMode::READ_ONLY);
        auto profile = meta->find("input", tx);
        require(profile && *profile == expected, "stale fixture");
        meter.bytes += profile->size()+5;
        meter.copied += profile->size();
        ++meter.records;
        call(&tx);
    }

    template<class F>
    bool point(const Table& table, const std::string& id, Meter& m, const Tx& tx, F&& consume) const {
#if AGENT_MEMORY_SCREEN_BORROWED
        if (!owning) {
            auto status = table.with_value_view(id, m.budget, [&](mdbxc::MappedBytes value) {
                ++m.records;
                m.bytes += value.size+id.size();
                consume(value.data, value.size);
            }, tx);
            require(status == mdbxc::ReadStatus::Complete || status == mdbxc::ReadStatus::NotFound,
                    "managed point failed");
            return status == mdbxc::ReadStatus::Complete;
        }
#endif
        auto value = table.find(id, tx);
        if (!value) return false;
        ++m.records;
        m.bytes += value->size()+id.size();
        m.copied += value->size();
        consume(reinterpret_cast<const std::uint8_t*>(value->data()), value->size());
        return true;
    }

    std::size_t extent(Column col, Id i) const {
        return stride[col] * std::min(n-i, block[col]);
    }

    template<class F>
    void one(Column col, Id row, const Tx* tx, Meter& m, F&& consume) const {
        require(row < n, "foreign row");
        if (!tx) {
            m.bytes += stride[col];
            ++m.records;
            consume(ram[col].data()+row*stride[col]);
            return;
        }
        const auto first = row-row%block[col];
        require(point(*cols[col], key(row/block[col]), m, *tx,
            [&](const std::uint8_t* v, std::size_t size) {
                require(size == extent(col, first), "malformed point");
                consume(v+(row-first)*stride[col]);
            }), "missing point");
    }

    template<class F>
    void scan(Column col, const Tx* tx, Meter& m, F&& consume, Id stop = 0) const {
        const auto pack = block[col];
        const auto end = stop ? std::min(n, (stop+pack-1)/pack*pack) : n;
        if (!tx) {
            for (Id i = 0; i < end; i += pack) {
                m.bytes += extent(col, i);
                ++m.records;
                consume(i, ram[col].data()+i*stride[col], std::min(n-i, pack));
            }
            return;
        }
        Id i = 0;
        auto visit = [&](const void* k, std::size_t ks, const void* p, std::size_t size) {
            require(i < n && ks == 4 && !std::memcmp(k, key(i/pack).data(), 4) &&
                    size == extent(col, i), "broken scan");
            ++m.records;
            m.bytes += size+ks;
            consume(i, static_cast<const std::uint8_t*>(p), std::min(n-i, pack));
            i += std::min(n-i, pack);
            return true;
        };
        auto& table = *cols[col];
        const auto first = key(0), last = key((end-1)/pack);
#if AGENT_MEMORY_SCREEN_BORROWED
        if (!owning) {
            const auto result = table.for_each_range_view(first, last, m.budget,
                [&](mdbxc::MappedBytes k, mdbxc::MappedBytes v) {
                    return visit(k.data, k.size, v.data, v.size);
                }, *tx);
            require(result == mdbxc::ReadStatus::Complete, "managed scan failed");
        } else
#endif
        {
            require(table.for_each_range(first, last, [&](const std::string& k, const std::string& v) {
                m.copied += k.size()+v.size();
                return visit(k.data(), k.size(), v.data(), v.size());
            }, *tx), "owning scan failed");
        }
        require(i == end, "short scan");
    }

    // Strictly ordered unique row IDs let a route read a block at most once.
    // The consumer must not issue another read inside the callback.
    template<class F>
    void gather(Column col, const std::vector<Id>& rows, const Tx* tx, Meter& m, F&& use) const {
        std::size_t j = 0;
        while (j < rows.size()) {
            const auto first = rows[j];
            require(first < n && (j == 0 || rows[j-1] < first), "invalid sorted gather");
            if (!tx || block[col] == 1) {
                one(col, first, tx, m, [&](const std::uint8_t* v) { use(j, v); });
                ++j;
                continue;
            }
            const auto start = first-first%block[col];
            require(point(*cols[col],key(first/block[col]),m,*tx,
                [&](const std::uint8_t* v, std::size_t bytes) {
                    require(bytes == extent(col, start), "invalid gather block");
                    while (j < rows.size() && rows[j] < start+block[col]) {
                        require(rows[j] < n && (j == 0 || rows[j-1] < rows[j]), "gather order");
                        use(j, v+(rows[j]-start)*stride[col]);
                        ++j;
                    }
                }), "missing gather block");
        }
    }

    template<class F>
    void word(const std::string& term, const Tx* tx, Meter& m, F&& consume) const {
        if (tx) {
            point(*words, term, m, *tx, consume);
            return;
        }
        auto it = lex.find(term);
        if (it != lex.end()) {
            ++m.records;
            m.bytes += it->second.size();
            consume(reinterpret_cast<const std::uint8_t*>(it->second.data()), it->second.size());
        }
    }

    void ingest(const Json&, const fs::path&, const Adc&, Json&);
    void read_lsq(const std::string& path, bool build);
    std::string side;
};

} // namespace screen
#endif
