#include "storage.hpp"

#include <iostream>

namespace screen {
namespace {
using Order = mdbxc::TableKeyOrder;
using Open = mdbxc::TableOpenStatus;
using Mode = mdbxc::TableOpenMode;
using Status = mdbxc::ReadStatus;
using Bound = mdbxc::TransactionTable;
using Budget = mdbxc::ReadBudget;

void mixed(const fs::path& path, bool track) {
    mdbxc::Config config;
    config.pathname = path.string();
    config.track_table_bindings = track;
    config.no_subdir = true;
    config.max_dbs = 6;
    auto host = agent_memory::MdbxStorageContext::attach(mdbxc::Connection::create(config));
    auto conn = host->connection();
    Table ordinary(conn,"codes");
    ordinary.insert_or_assign("x","old");
    auto tx = conn->transaction(TxMode::READ_ONLY);
    Bound strict;
    require(conn->inspect_table("codes",tx,Order::Bytewise).status == mdbxc::TableStatus::FlagsMatch,
            "typed inspection");
    auto result = strict.open(conn,"codes",Mode::Existing,tx);
    require(result == (track ? Open::Opened : Open::UnverifiedComparator), "wrong binding provenance");
    if (!track) return;
    Budget budget({});
    require(strict.with_value_view(bytes("x"),budget,[](auto v) {
        return v.size == 3 && !std::memcmp(v.data,"old",3);
    },tx) == Status::Complete, "first binding");
    tx.rollback();
    tx.begin();
    require(strict.with_value_view(bytes("x"),budget,[](auto) { return true; },tx) ==
            Status::InvalidTransaction, "handle outlived its activation");
    require(strict.open(conn,"codes",Mode::Existing,tx,Order::UInt64) == Open::FlagsMismatch,
            "integer reinterpretation of bytewise keys");
    require(strict.open(conn,"absent",Mode::Existing,tx) == Open::NotFound, "created missing DBI");
}

void interval(const fs::path& path) {
    mdbxc::Config config;
    config.pathname = path.string();
    config.no_subdir = true;
    config.max_dbs = 6;
    auto conn = mdbxc::Connection::create(config);
    Bound ids, directory;
    auto tx = conn->transaction();
    require(ids.open(conn,"ids",Mode::CreateOnly,tx,Order::UInt64) == Open::Opened &&
            directory.open(conn,"directory",Mode::CreateOnly,tx) == Open::Opened, "mixed create");
    for (std::uint64_t id : {257,255,1,256,2,10}) {
        mdbxc::MappedBytes k{reinterpret_cast<const unsigned char*>(&id),sizeof(id)};
        require(ids.insert(k,bytes("a"),tx) && directory.insert(bytes(key(Id(id))),bytes("a"),tx),
                "numeric insert");
    }
    tx.commit();
    auto read = conn->transaction(TxMode::READ_ONLY);
    require(ids.open(conn,"ids",Mode::Existing,read,Order::UInt64) == Open::Opened &&
            directory.open(conn,"directory",Mode::Existing,read) == Open::Opened, "rebind");
    const std::uint64_t start = 2;
    const auto first = key(2);
    const mdbxc::MappedBytes k{reinterpret_cast<const unsigned char*>(&start),sizeof(start)};
    for (bool numeric : {false,true}) {
        for (bool short_cap : {false,true}) {
            const auto expectation = std::array<Id,4>{2,10,255,256};
            std::size_t visits = 0;
            const auto width = numeric ? 8u : 4u;
            Budget budget({width,1,4,4*(width+1)-unsigned(short_cap),4});
            const auto result = (numeric ? ids : directory).for_each_from_view(
                numeric ? k : bytes(first),budget,[&](auto id, auto value) {
                    const std::uint64_t expected = expectation.at(visits++);
                    const auto be = key(Id(expected));
                    require(id.size == width && value.size == 1 && *value.data == 'a' &&
                            (numeric ? !std::memcmp(id.data,&expected,8) : !std::memcmp(id.data,be.data(),4)),
                            "key order");
                    return visits < expectation.size();
                },read);
            require(result == (short_cap ? Status::LimitExceeded : Status::Stopped) &&
                    visits == 4-unsigned(short_cap) && budget.usage().probes == 4 &&
                    budget.usage().bytes == visits*(width+1), "bound or end probe");
        }
    }
}

// Two fixed slots share one physical value. This control isolates physical
// rebasing; only the separate publisher fixture has model and source gates.
void shared_block(const fs::path& path) {
    mdbxc::Config config;
    config.pathname = path.string();
    config.no_subdir = true;
    config.max_dbs = 4;
    auto conn = mdbxc::Connection::create(config);
    const auto id = bytes("B");
    using Pair = std::array<std::uint64_t,2>;
    const auto view = [](const Pair& p) {
        return mdbxc::MappedBytes{reinterpret_cast<const unsigned char*>(p.data()),sizeof(p)};
    };
    Pair oracle{1,1};
    {
        auto tx = conn->transaction();
        Bound blocks;
        require(blocks.open(conn,"slots",Mode::CreateOnly,tx) == Open::Opened &&
                blocks.insert(id,view(oracle),tx),"create shared row");
        tx.commit();
    }
    auto read = [&](const Bound& table, const Tx& tx, Budget& limit, Pair& value) {
        return table.with_value_view(id,limit,[&](auto v) {
            require(v.size == sizeof(value), "malformed shared row");
            std::memcpy(value.data(),v.data,v.size);
            return true;
        },tx);
    };
    auto check_current = [&] {
        auto pin = conn->transaction(TxMode::READ_ONLY);
        Bound table;
        Budget budget({});
        Pair actual{};
        require(table.open(conn,"slots",Mode::Existing,pin) == Open::Opened &&
                read(table,pin,budget,actual) == Status::Complete &&
                actual == oracle,"lost sibling or partially committed change");
        return actual;
    };
    enum class Attempt { Apply, StaleCopy, Short };
    auto publish = [&](Pair captured, std::size_t slot, Attempt mode) {
        auto tx = conn->transaction();
        Bound table;
        require(table.open(conn,"slots",Mode::Existing,tx) == Open::Opened,"open shared row");
        Budget limit({1,sizeof(Pair),2,2*(1+sizeof(Pair))-unsigned(mode == Attempt::Short),2});
        Pair current{};
        require(read(table,tx,limit,current) == Status::Complete, "reread latest shared row");
        if (current[slot] != captured[slot]) {
            tx.rollback();
            return false;
        }
        Pair expected = current;
        ++expected[slot];
        Pair write = mode == Attempt::StaleCopy ? captured : current;
        ++write[slot];
        require(table.update(id,view(write),tx),"update shared row");
        Pair staged{};
        const auto result = read(table,tx,limit,staged);
        require(result == (mode == Attempt::Short ? Status::LimitExceeded : Status::Complete),
                "incorrect budget accounting");
        if (result != Status::Complete || staged != expected) {
            tx.rollback();
            return false;
        }
        tx.commit();
        ++oracle[slot];
        return true;
    };
    for (unsigned i = 0; i < 16; ++i) {
        const auto old = check_current();
        const auto x = i%2, y = 1-x;
        require(publish(old,y,Attempt::Apply),"intervening neighbor");
        require(!publish(old,x,Attempt::StaleCopy),"lost neighbor allowed");
        check_current();
        require(!publish(old,x,Attempt::Short),"postcheck limit ignored");
        check_current();
        require(publish(old,x,Attempt::Apply),"unrelated slot blocked");
        require(!publish(old,x,Attempt::Apply),"reused predecessor");
        check_current();
    }
    std::cout << "shared: 16 rebases, 16 stale copies, 16 short postchecks, 16 races\n";
}

} // namespace

void check_chain(const fs::path& dir) {
    mixed(dir/"untracked.mdb",false);
    mixed(dir/"tracked.mdb",true);
    interval(dir/"range.mdb");
    shared_block(dir/"slots.mdb");
    std::cout << "strict: mixed provenance, activation, typed order and physical limits\n";
}

} // namespace screen
