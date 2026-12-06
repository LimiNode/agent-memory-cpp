#include <mdbx_containers/common.hpp>

#include <array>
#include <charconv>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <exception>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <limits>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

#ifdef _WIN32
#include <windows.h>
#include <psapi.h>
#else
#include <sys/resource.h>
#endif

namespace {

namespace fs = std::filesystem;
using Clock = std::chrono::steady_clock;
using namespace std::chrono_literals;
using mdbxc::TransactionMode;

constexpr std::string_view fixture_magic = "product-search-frontier-v1";
constexpr std::string_view source_bytes = "bounded revision-qualified source fixture\n";
constexpr std::array<std::string_view, 3> ids{"lead", "tail", "new"};

void require(bool ok, const char* message) {
    if (!ok) {
        throw std::runtime_error(message);
    }
}

void check(int result) {
    if (result != MDBX_SUCCESS) {
        throw std::runtime_error(mdbx_strerror(result));
    }
}

std::uint64_t number(std::string_view value) {
    std::uint64_t result{};
    const auto parsed = std::from_chars(value.data(), value.data() + value.size(), result);
    require(parsed.ec == std::errc{} && parsed.ptr == value.data() + value.size(), "invalid integer");
    return result;
}

std::string key(std::string_view field, std::string_view id) {
    return std::string(field) + "/" + std::string(id);
}

void write_small_file(const fs::path& path, std::string_view bytes) {
    std::ofstream out(path, std::ios::binary);
    out.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
    out.close();
    require(static_cast<bool>(out), "fixture file write failed");
}

bool matches_small_file(const fs::path& path, std::string_view expected) {
    std::ifstream in(path, std::ios::binary);
    std::string bytes(expected.size() + 1U, '\0');
    in.read(bytes.data(), static_cast<std::streamsize>(bytes.size()));
    return in.eof() && !in.bad() && in.gcount() == static_cast<std::streamsize>(expected.size())
        && std::string_view(bytes.data(), expected.size()) == expected;
}

class Table {
public:
    explicit Table(mdbxc::Transaction& txn) : txn_(txn.handle()) {
        require(txn_ != nullptr, "inactive transaction");
        check(mdbx_dbi_open(txn_, nullptr, MDBX_DB_DEFAULTS, &dbi_));
    }

    std::optional<std::string> get(std::string_view name) const {
        auto k = val(name);
        MDBX_val v{};
        const auto result = mdbx_get(txn_, dbi_, &k, &v);
        if (result == MDBX_NOTFOUND) {
            return std::nullopt;
        }
        check(result);
        return std::string(static_cast<const char*>(v.iov_base), v.iov_len);
    }

    std::uint64_t get_number(std::string_view name) const {
        const auto value = get(name);
        require(value.has_value(), "missing fixture integer");
        return number(*value);
    }

    void put(std::string_view name, std::string_view value) const {
        auto k = val(name);
        auto v = val(value);
        check(mdbx_put(txn_, dbi_, &k, &v, MDBX_UPSERT));
    }

    void put(std::string_view name, std::uint64_t value) const {
        put(name, std::to_string(value));
    }

    void bump(std::string_view name) const {
        const auto value = get_number(name);
        require(value != std::numeric_limits<std::uint64_t>::max(), "fixture counter exhausted");
        put(name, value + 1U);
    }

private:
    static MDBX_val val(std::string_view text) {
        MDBX_val result{};
        result.iov_base = const_cast<char*>(text.data());
        result.iov_len = text.size();
        return result;
    }

    MDBX_txn* txn_;
    MDBX_dbi dbi_{};
};

struct ContextTag {};

struct Store {
    explicit Store(const fs::path& root) {
        require(matches_small_file(root / ".frontier-fixture", fixture_magic), "not a frontier fixture");
        mdbxc::Config config;
        config.pathname = (root / "fixture.mdbx").u8string();
        config.size_lower = 64 * 1024;
        config.size_now = 128 * 1024;
        config.size_upper = 16 * 1024 * 1024;
        config.growth_step = 64 * 1024;
        connection = mdbxc::Connection::create(config);
    }

    // The test token identifies this open session, not the database filename,
    // a recycled pointer, or a claim that IDs survive context replacement.
    std::shared_ptr<const ContextTag> context = std::make_shared<ContextTag>();
    std::shared_ptr<mdbxc::Connection> connection;
};

void initialize(const fs::path& root) {
    require(fs::create_directory(root), "fixture directory already exists");
    write_small_file(root / ".frontier-fixture", fixture_magic);
    write_small_file(root / "cas.txt", source_bytes);
    const Store store(root);
    auto txn = store.connection->transaction(TransactionMode::WRITABLE);
    const Table table(txn);
    table.put("fixture.magic", fixture_magic);
    table.put("index.publication", 1U);
    table.put("manifest.publication", 1U);
    table.put("source.binding", 1U);
    table.put("query.epoch", 1U);
    table.put("unrelated.epoch", 1U);
    table.put("index/lead", "4 8");
    table.put("index/tail", "1 12");
    for (const auto id : ids) {
        table.put(key("canonical", id), 1U);
    }
    txn.commit();
}

struct Policy {
    // Synthetic host evidence only; not a token or a production authority.
    bool allow = true;
    std::uint64_t grants = 1U;
    std::uint64_t disclosure = 1U;
};

bool operator==(const Policy& lhs, const Policy& rhs) {
    return lhs.allow == rhs.allow && lhs.grants == rhs.grants && lhs.disclosure == rhs.disclosure;
}

struct Hit {
    std::string_view id; // static fixture vocabulary, not a transaction view
    std::uint64_t revision{};
    double score{};
};

struct Observation {
    std::shared_ptr<const ContextTag> context;
    std::uint64_t snapshot{};
    std::uint64_t publication{};
    std::uint64_t binding{};
    std::uint64_t query_epoch{}; // fixture oracle, never a witness implementation
    std::uint64_t unrelated_epoch{};
    bool coherent{};
    std::optional<Hit> hit;
    std::array<std::uint64_t, ids.size()> canonical{};
};

std::optional<Hit> rank(const Table& table) {
    struct Row {
        std::uint64_t tf{};
        std::uint64_t length{};
        std::uint64_t revision{};
    };
    std::array<Row, ids.size()> rows{};
    std::uint64_t count{}, df{}, length{};
    for (std::size_t i = 0; i < ids.size(); ++i) {
        const auto input = table.get(key("index", ids[i]));
        if (!input) {
            continue;
        }
        const std::string_view text(*input);
        const auto sep = text.find(' ');
        require(sep != std::string_view::npos, "malformed fixture row");
        const auto tf = number(text.substr(0, sep));
        const auto tokens = number(text.substr(sep + 1U));
        require(tokens > 0U && tokens >= tf, "invalid fixture counts");
        rows[i] = {tf, tokens, table.get_number(key("canonical", ids[i]))};
        ++count;
        df += static_cast<std::uint64_t>(tf > 0U);
        length += tokens;
    }
    if (df == 0U) {
        return std::nullopt;
    }
    // Single-term BM25 toy corpus: scope-local statistics include ineligible rows.
    constexpr double k1 = 1.2;
    constexpr double b = 0.75;
    const double ddf = static_cast<double>(df);
    const double n = static_cast<double>(count);
    const double avg = static_cast<double>(length) / n;
    const double idf = std::log1p((n - ddf + 0.5) / (ddf + 0.5));
    std::optional<Hit> best;
    for (std::size_t i = 0; i < ids.size(); ++i) {
        const auto row = rows[i];
        if (row.tf == 0U || row.revision == 0U) {
            continue;
        }
        const auto tf = static_cast<double>(row.tf);
        const double norm = 1.0 - b + b * static_cast<double>(row.length) / avg;
        const double score = idf * tf * (k1 + 1.0) / (tf + k1 * norm);
        if (!best || score > best->score || (score == best->score && ids[i] < best->id)) {
            best = Hit{ids[i], row.revision, score};
        }
    }
    return best;
}

Observation observe(const Store& store, bool rank_result) {
    auto txn = store.connection->transaction(TransactionMode::READ_ONLY);
    const auto snapshot = mdbx_txn_id(txn.handle());
    require(snapshot != 0U, "invalid active read snapshot");
    const Table table(txn);
    require(table.get("fixture.magic") == fixture_magic, "not a frontier database");
    const auto publication = table.get_number("index.publication");
    // Deliberately separate gate: ID equality cannot certify publication coherence.
    Observation observation{store.context, snapshot, publication, table.get_number("source.binding"),
            table.get_number("query.epoch"), table.get_number("unrelated.epoch"),
            publication == table.get_number("manifest.publication"),
            rank_result ? rank(table) : std::nullopt};
    if (rank_result) {
        for (std::size_t i = 0; i < ids.size(); ++i) {
            observation.canonical[i] = table.get_number(key("canonical", ids[i]));
        }
    }
    return observation;
}

bool same_selected_revision(const Observation& first, const Observation& last) {
    if (!first.hit) {
        return false;
    }
    for (std::size_t i = 0; i < ids.size(); ++i) {
        if (ids[i] == first.hit->id) {
            return first.hit->revision == last.canonical[i];
        }
    }
    return false;
}

bool same_snapshot(const Observation& first, const Observation& last) {
    return first.context == last.context && first.snapshot == last.snapshot;
}

// F2/F3 below deliberately model candidate witness coverage only. Neither
// fixture's publication value nor its extra version counter is a product API.
std::array<bool, 4> decisions(const Observation& first, const Observation& last,
                              const Policy& initial, const Policy& current, bool source_ok) {
    const bool admissible = first.context == last.context && first.coherent && last.coherent
        && initial.allow && current == initial && source_ok && first.binding == last.binding;
    const bool same_publication = first.publication == last.publication;
    return {admissible && same_selected_revision(first, last), admissible && same_snapshot(first, last),
            admissible && same_publication, admissible && same_publication && same_selected_revision(first, last)};
}

void mutate(const Store& store, std::string_view change) {
    auto txn = store.connection->transaction(TransactionMode::WRITABLE);
    const Table table(txn);
    require(table.get("fixture.magic") == fixture_magic, "not a frontier database");
    bool lexical = false;
    if (change == "selected-revision") {
        table.bump("canonical/lead");
    } else if (change == "leader" || change == "index-ineligible-leader") {
        table.put("index/new", "20 20");
        table.put("canonical/new", change == "leader" ? 1U : 0U);
        lexical = true;
    } else if (change == "admit-existing-leader") {
        table.put("canonical/new", 1U);
    } else if (change == "statistics") {
        table.put("index/tail", "1 90");
        lexical = true;
    } else if (change == "delete") {
        table.put("canonical/lead", 0U);
    } else if (change == "restore-revision") {
        table.put("canonical/lead", 1U);
    } else if (change == "unrelated") {
        table.bump("unrelated.epoch");
    } else if (change == "rollback") {
        table.bump("canonical/lead");
        table.bump("query.epoch");
        txn.rollback();
        return;
    } else if (change == "source-binding") {
        table.bump("source.binding");
    } else if (change == "incomplete-publication") {
        table.bump("index.publication");
    } else {
        throw std::runtime_error("unknown fixture mutation");
    }
    if (lexical) {
        table.bump("index.publication");
        table.bump("manifest.publication");
    }
    if (change != "unrelated") {
        table.bump("query.epoch");
    }
    txn.commit();
}

void report(std::string_view name, const Observation& first, const Observation& last,
            const Policy& initial, const Policy& current, bool source_ok,
            const std::array<bool, 4>& expected) {
    const auto actual = decisions(first, last, initial, current, source_ok);
    std::cout << name << ',' << first.snapshot << ',' << last.snapshot << ','
              << first.coherent << ',' << last.coherent << ','
              << (first.hit ? first.hit->id : "-") << ',' << (last.hit ? last.hit->id : "-") << ','
              << (first.hit ? first.hit->score : -1.) << ',' << (last.hit ? last.hit->score : -1.);
    for (const auto accepted : actual) {
        std::cout << ',' << accepted;
    }
    std::cout << '\n';
    require(actual == expected, "frontier control failed");
}

void control_header() {
    std::cout << "case,t0_id,t1_id,t0_coherent,t1_coherent,t0_hit,t1_hit,t0_score,t1_score,f0,f1,f2_model,f3_model\n";
    std::cout.precision(17);
}

void controls(const fs::path& root) {
    control_header();
    const Policy normal{};
    const std::array<bool, 4> accept{true, true, true, true};
    const std::array<bool, 4> reject{false, false, false, false};

    const auto run = [&](const char* name, const std::array<bool, 4>& expected, auto intervene,
                         std::string_view t1_hit = "lead", bool expect_stat_change = false,
                         const Policy& after = {}, std::string_view preparation = {}) {
        const auto dir = root / name;
        initialize(dir);
        const Store store(dir);
        if (!preparation.empty()) {
            mutate(store, preparation);
        }
        const auto t0 = observe(store, true);
        intervene(store, dir);
        const bool valid_bytes = matches_small_file(dir / "cas.txt", source_bytes);
        const auto t1 = observe(store, true);
        require(t0.hit && t0.hit->id == "lead", "fixture T0 winner drift");
        require(t1.hit && t1.hit->id == t1_hit, "fixture T1 winner drift");
        if (expect_stat_change) {
            require(t0.hit->score != t1.hit->score, "statistics mutation did not change selected score");
        }
        report(name, t0, t1, normal, after, valid_bytes, expected);
    };
    const auto noop = [](const Store&, const fs::path&) {};
    const auto apply = [](std::string_view change) {
        return [change](const Store& store, const fs::path&) { mutate(store, change); };
    };
    run("unchanged", accept, noop);
    run("selected-revision", {false, false, true, false}, apply("selected-revision"));
    run("new-leader", {true, false, false, false}, apply("leader"), "new");
    run("unselected-statistics", {true, false, false, false}, apply("statistics"), "lead", true);
    run("delete", {false, false, true, false}, apply("delete"), "tail");
    run("canonical-newly-admitted", {true, false, true, true}, apply("admit-existing-leader"), "new",
        false, normal, "index-ineligible-leader");
    run("selected-aba", {true, false, true, true}, [](const Store& store, const fs::path&) {
        mutate(store, "selected-revision");
        mutate(store, "restore-revision");
    });
    run("unrelated-commit", {true, false, true, true}, apply("unrelated"));
    run("rolled-back-write", accept, apply("rollback"));
    run("revoked-policy", reject, noop, "lead", false, Policy{false, 2U, 1U});
    run("changed-grant", reject, noop, "lead", false, Policy{true, 2U, 1U});
    run("revoked-disclosure", reject, noop, "lead", false, Policy{true, 1U, 2U});
    run("changed-source-binding", reject, apply("source-binding"));
    run("corrupt-cas", reject, [](const Store&, const fs::path& dir) {
        write_small_file(dir / "cas.txt", "corrupt fixture bytes");
    });
    run("preexisting-incomplete", reject, noop, "lead", false, normal, "incomplete-publication");
    run("new-incomplete-publication", reject, apply("incomplete-publication"));

    const auto dir = root / "reopen";
    initialize(dir);
    const auto first = [&dir] {
        const Store original(dir);
        return observe(original, true);
    }();
    const Store reopened(dir);
    const auto last = observe(reopened, true);
    require(first.snapshot == last.snapshot, "reopen control did not reproduce equal numeric IDs");
    report("reopen-context-replacement", first, last, normal, normal, true, reject);

    const auto foreign_dir = root / "foreign";
    initialize(foreign_dir);
    const Store foreign(foreign_dir);
    const auto foreign_observation = observe(foreign, true);
    require(last.snapshot == foreign_observation.snapshot, "foreign control expected equal numeric IDs");
    report("foreign-environment", last, foreign_observation, normal, normal, true, reject);
}

// A started reader prints one event and accepts one controlled build-driver
// command. No shell is involved in launching either process.
void ready() {
    std::cout << "READY" << std::endl;
    std::string line;
    require(static_cast<bool>(std::getline(std::cin, line)) && line == "GO", "missing GO command");
}

void cross_control(const Store& store) {
    const auto t0 = observe(store, true);
    ready();
    const auto t1 = observe(store, true);
    require(t0.hit && t1.hit && t0.hit->id == "lead" && t1.hit->id == "new", "cross-process leader drift");
    control_header();
    report("external-committed-leader", t0, t1, {}, {}, true, {true, false, false, false});
}

std::int64_t ns(Clock::duration duration) {
    return std::chrono::duration_cast<std::chrono::nanoseconds>(duration).count();
}

std::uint64_t peak_rss_bytes() {
#ifdef _WIN32
    PROCESS_MEMORY_COUNTERS counters{};
    require(GetProcessMemoryInfo(GetCurrentProcess(), &counters, sizeof(counters)) != 0, "RSS unavailable");
    return static_cast<std::uint64_t>(counters.PeakWorkingSetSize);
#else
    rusage counters{};
    require(getrusage(RUSAGE_SELF, &counters) == 0, "RSS unavailable");
#ifdef __APPLE__
    return static_cast<std::uint64_t>(counters.ru_maxrss);
#else
    return 1024U * static_cast<std::uint64_t>(counters.ru_maxrss);
#endif
#endif
}

struct Sample {
    std::int64_t total{}, capture{}, source{}, validate{}, witness{};
    std::uint64_t first_id{}, last_id{}, query_delta{}, unrelated_delta{};
    const char* outcome{};
};

Sample request(const Store& store, const fs::path& cas, std::chrono::milliseconds hydration) {
    const auto start = Clock::now();
    const auto first = observe(store, true);
    const auto h0 = Clock::now();
    const bool source_ok = matches_small_file(cas, source_bytes);
    if (hydration != 0ms) {
        std::this_thread::sleep_for(hydration);
    }
    const auto h1 = Clock::now();
    const auto last = observe(store, false);
    const auto w0 = Clock::now();
    const bool witness_equal = same_snapshot(first, last);
    const auto end = Clock::now();
    require(last.query_epoch >= first.query_epoch && last.unrelated_epoch >= first.unrelated_epoch,
            "fixture oracle counters moved backwards");
    const auto query_delta = last.query_epoch - first.query_epoch;
    const auto unrelated_delta = last.unrelated_epoch - first.unrelated_epoch;
    const char* outcome = "ok";
    if (!source_ok || !first.coherent || !last.coherent || first.binding != last.binding) {
        outcome = "error";
    } else if (end - start > 100ms) {
        outcome = "budget";
    } else if (witness_equal && (query_delta != 0U || unrelated_delta != 0U)) {
        outcome = "false_accept";
    } else if (!witness_equal) {
        outcome = query_delta != 0U ? "query_changed"
                 : unrelated_delta != 0U ? "conservative" : "unexplained";
    }
    return {ns(end - start), ns(h0 - start), ns(h1 - h0), ns(w0 - h1), ns(end - w0),
            first.snapshot, last.snapshot, query_delta, unrelated_delta, outcome};
}

std::uint64_t writes(const Store& store, unsigned rate, bool relevant, Clock::time_point deadline) {
    if (rate == 0U) {
        return 0U;
    }
    const auto interval = std::chrono::nanoseconds(1'000'000'000U / rate);
    auto next = Clock::now() + interval / 2;
    std::uint64_t committed{};
    bool alternate = false;
    while (next < deadline) {
        std::this_thread::sleep_until(next);
        const auto start = Clock::now();
        if (start >= deadline) {
            break;
        }
        mutate(store, !relevant ? "unrelated" : alternate ? "restore-revision" : "selected-revision");
        ++committed;
        alternate = !alternate;
        // Do not catch up by issuing an unbounded burst after scheduler stalls.
        next = start + interval;
    }
    return committed;
}

void workload(const Store& store, const fs::path& cas, unsigned readers, unsigned rate, bool relevant,
              std::chrono::milliseconds duration, std::chrono::milliseconds hydration, bool external) {
    std::vector<std::vector<Sample>> buckets(readers);
    std::vector<std::exception_ptr> errors(readers + 1U);
    std::vector<std::thread> threads;
    threads.reserve(readers + 1U);
    if (external) {
        ready();
    }
    const auto start = Clock::now();
    const auto deadline = start + duration;
    std::uint64_t write_count{};
    try {
        if (!external && rate != 0U) {
            threads.emplace_back([&] {
                try {
                    write_count = writes(store, rate, relevant, deadline);
                } catch (...) {
                    errors.back() = std::current_exception();
                }
            });
        }
        for (unsigned i = 0; i < readers; ++i) {
            threads.emplace_back([&, i] {
                try {
                    while (Clock::now() < deadline) {
                        buckets[i].push_back(request(store, cas, hydration));
                        std::this_thread::sleep_for(1ms);
                    }
                } catch (...) {
                    errors[i] = std::current_exception();
                }
            });
        }
    } catch (...) {
        for (auto& thread : threads) {
            thread.join();
        }
        throw;
    }
    for (auto& thread : threads) {
        thread.join();
    }
    const auto elapsed = ns(Clock::now() - start);
    for (const auto& error : errors) {
        if (error) {
            std::rethrow_exception(error);
        }
    }
    std::cout << "#elapsed_ns," << elapsed << ",peak_rss_bytes," << peak_rss_bytes()
              << ",same_process_commits," << write_count << '\n';
    std::cout << "reader,total_ns,capture_ns,source_ns,validate_ns,witness_compare_ns,t0_id,t1_id,"
                 "query_delta,unrelated_delta,outcome\n";
    for (unsigned i = 0; i < readers; ++i) {
        for (const auto& s : buckets[i]) {
            std::cout << i << ',' << s.total << ',' << s.capture << ',' << s.source << ',' << s.validate
                      << ',' << s.witness << ',' << s.first_id << ',' << s.last_id << ',' << s.query_delta
                      << ',' << s.unrelated_delta << ',' << s.outcome << '\n';
        }
    }
}

unsigned arg(const char* text, unsigned min, unsigned max) {
    const auto result = number(text);
    require(result >= min && result <= max, "numeric argument out of bounds");
    return static_cast<unsigned>(result);
}

bool relevance(std::string_view scope) {
    require(scope == "same" || scope == "independent", "invalid writer scope");
    return scope == "same";
}

} // namespace

int main(int argc, char** argv) try {
    if (argc == 2 && std::string_view(argv[1]) == "version") {
        std::cout << mdbx_version.major << '.' << mdbx_version.minor << '.' << mdbx_version.patch << '.'
                  << mdbx_version.tweak << ' ' << mdbx_version.git.commit << '\n'
                  << FRONTIER_RUNNER_SHA256 << '\n' << FRONTIER_NATIVE_SHA256 << '\n';
        return 0;
    }
    require(argc >= 3, "use: version | controls | init | mutate | cross-control | workload | writer");
    const std::string_view command(argv[1]);
    const auto directory = fs::u8path(argv[2]);
    if (command == "init" && argc == 3) {
        initialize(directory);
    } else if (command == "controls" && argc == 3) {
        require(fs::create_directory(directory), "controls directory already exists");
        controls(directory);
    } else {
        const Store store(directory);
        if (command == "mutate" && argc == 4) {
            mutate(store, argv[3]);
        } else if (command == "cross-control" && argc == 3) {
            cross_control(store);
        } else if (command == "workload" && argc == 9) {
            const std::string_view writer(argv[8]);
            require(writer == "same-process" || writer == "external", "invalid writer process");
            workload(store, directory / "cas.txt", arg(argv[3], 1, 8), arg(argv[4], 0, 100),
                     relevance(argv[5]), std::chrono::milliseconds(arg(argv[6], 100, 5000)),
                     std::chrono::milliseconds(arg(argv[7], 0, 50)), writer == "external");
        } else if (command == "writer" && argc == 6) {
            const auto rate = arg(argv[3], 1, 100);
            const bool relevant = relevance(argv[4]);
            const auto duration = std::chrono::milliseconds(arg(argv[5], 100, 6000));
            ready();
            const auto start = Clock::now();
            const auto count = writes(store, rate, relevant, start + duration);
            std::cout << "commits," << count << ",elapsed_ns," << ns(Clock::now() - start) << '\n';
        } else {
            throw std::runtime_error("invalid arguments");
        }
    }
    return 0;
} catch (const std::exception& e) {
    std::cerr << "frontier: " << e.what() << '\n';
    return 1;
}
