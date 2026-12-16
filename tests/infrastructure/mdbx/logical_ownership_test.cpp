/// \file logical_ownership_test.cpp
/// \brief Fixture only: lease metadata is not part of any journal or public storage profile.

#include <mdbx_containers/KeyValueTable.hpp>

#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <limits>
#include <optional>
#include <stdexcept>
#include <string>

namespace {
using Number = std::uint64_t;
constexpr auto kMax = (std::numeric_limits<Number>::max)();

void require(bool ok, const char* message) {
    if(!ok) throw std::runtime_error(message);
}

// Host-local test representation only. The key is the physical journal namespace,
// never a workflow/session ID. Owner labels do not convey authority.
struct Row final {
    Number owner, epoch, expires, last_clock;
};
struct Claim final {
    std::string journal;
    Row row;
};

class Fixture final {
  public:
    explicit Fixture(const std::shared_ptr<mdbxc::Connection>& connection)
        : m_connection(connection), m_leases(connection, "fixture_leases"),
          m_heads(connection, "fixture_heads") {}

    std::optional<Claim> acquire(const std::string& journal, Number owner, Number now, Number ttl) {
        auto txn = m_connection->transaction();
        const auto old = m_leases.find(journal, txn).value_or(Row{});
        if(!owner || journal.empty() || !ttl || ttl > kMax - now || now < old.last_clock ||
           old.epoch == kMax || (old.owner && now < old.expires)) return std::nullopt;
        const Claim token{journal, {owner, old.epoch + 1, now + ttl, now}};
        m_leases.insert_or_assign(journal, token.row, txn);
        txn.commit();
        return token;
    }

    std::optional<Claim> renew(Claim token, Number now, Number ttl) {
        auto txn = m_connection->transaction();
        if(!matches(token, now, txn) || !ttl || ttl > kMax - now ||
           now + ttl <= token.row.expires) return std::nullopt;
        token.row.expires = now + ttl;
        token.row.last_clock = now;
        m_leases.insert_or_assign(token.journal, token.row, txn);
        txn.commit();
        return token;
    }

    bool release(const Claim& token, Number now) {
        auto txn = m_connection->transaction();
        if(!matches(token, now, txn)) return false;
        // Retain the high-water epoch across release and reopen (ABA).
        m_leases.insert_or_assign(token.journal, Row{0, token.row.epoch, 0, now}, txn);
        txn.commit();
        return true;
    }

    bool valid(const Claim& token, Number now) const {
        auto txn = m_connection->transaction(mdbxc::TransactionMode::READ_ONLY);
        return matches(token, now, txn);
    }

    bool publish(const std::string& journal, const Claim& token, Number now, Number expected,
                 bool crash = false) {
        auto txn = m_connection->transaction();
        if(token.journal != journal || !matches(token, now, txn) || expected == kMax ||
           m_heads.find(journal, txn).value_or(0) != expected) return false;
        auto updated = token.row;
        updated.last_clock = now;
        m_leases.insert_or_assign(journal, updated, txn);
        m_heads.insert_or_assign(journal, expected + 1, txn);
        if(crash) std::_Exit(37); // Committed lease survives; this transaction must not.
        txn.commit();
        return true;
    }

    Number head(const std::string& journal) const { return m_heads.find(journal).value_or(0); }

  private:
    bool matches(const Claim& token, Number now, const mdbxc::Transaction& txn) const {
        const auto row = m_leases.find(token.journal, txn);
        return row && row->owner && row->owner == token.row.owner &&
            row->epoch == token.row.epoch && row->expires == token.row.expires &&
            row->last_clock <= now && now < row->expires;
    }

    std::shared_ptr<mdbxc::Connection> m_connection;
    mdbxc::KeyValueTable<std::string, Row> m_leases;
    mdbxc::KeyValueTable<std::string, Number> m_heads;
};

} // namespace

int main(int argc, char** argv) {
    require(argc == 3, "expected mode and fixture path");
    const std::string mode(argv[1]);
    mdbxc::Config config;
    config.pathname = argv[2];
    config.max_dbs = 8;
    Fixture ledger(mdbxc::Connection::create(config));
    const std::string a = "journal/a", b = "journal/b";
    if(mode == "crash") {
        const auto token = ledger.acquire(a, 1, 100, 10).value();
        require(token.row.epoch == 1, "wrong initial epoch");
        require(ledger.publish(a, token, 101, 0), "initial publication failed");
        require(ledger.valid(token, 109), "preliminary check failed");
        std::cout << "claimed" << std::endl;
        std::string command;
        require(std::getline(std::cin, command) && command == "crash", "lost test driver");
        ledger.publish(a, token, 109, 1, true);
        return 2;
    }
    if(mode == "contender") {
        require(!ledger.acquire(a, 2, 109, 20), "competing session stole a live resource");
        const auto other = ledger.acquire(b, 2, 109, 20).value();
        require(ledger.publish(b, other, 109, 0), "independent journal blocked");
        require(!ledger.publish(a, other, 109, 1), "foreign resource accepted");
        return 0;
    }
    if(mode == "recover") {
        const Claim stale{a, {1, 1, 110, 100}};
        require(ledger.head(a) == 1, "interrupted publication leaked");
        require(!ledger.acquire(a, 2, 109, 20), "crash cancelled an unexpired lease");
        require(!ledger.valid(stale, 110) && !ledger.renew(stale, 110, 10),
                "expired claim renewed at exact boundary");
        const auto next = ledger.acquire(a, 2, 110, 20).value();
        require(!ledger.publish(a, stale, 111, 1) && !ledger.release(stale, 111),
                "takeover did not fence previously validated writer");
        const auto renewed = ledger.renew(next, 112, 30).value();
        require(!ledger.publish(a, next, 113, 1) && !ledger.publish(a, renewed, 111, 1),
                "old deadline or clock regression admitted");
        require(!ledger.publish(a, renewed, 113, 0), "ownership bypassed head CAS");
        require(ledger.publish(a, renewed, 114, 1), "live claim refused");
        require(ledger.release(renewed, 115) && !ledger.release(renewed, 115), "release not fenced");
        return 0;
    }
    require(mode == "reopen", "unknown mode");
    const auto again = ledger.acquire(a, 1, 116, 10).value();
    require(again.row.epoch == 3 && !ledger.publish(a, {a, {1, 1, 126, 116}}, 117, 2),
            "same owner ABA after normal release");
    require(!ledger.acquire(a, 1, 117, 20), "same label is not a token");
    require(!ledger.acquire(b, 3, kMax - 3, 4), "deadline wrapped");
    require(ledger.publish(a, again, 118, 2) && ledger.head(a) == 3 && ledger.head(b) == 1,
            "unexpected journal state");
}
