#include <agent_memory/infrastructure/mdbx/MdbxEpisodeDestinationInternal.hpp>
#include <agent_memory/domain/Sha256.hpp>
#include <mdbx_containers/KeyValueTable.hpp>

#include <cstdlib>
#include <filesystem>
#include <iostream>
#include <stdexcept>
#include <string_view>
#include <type_traits>
#include <utility>
#include <vector>

namespace {
namespace am = agent_memory;
namespace ed = am::experimental::episode_detail;
using Stage = ed::WriteStage;
using Status = am::experimental::EpisodeReadStatus;
const am::ScopeId scope{"atomic-fixture"};
constexpr ed::Recipe recipe{am::KnowledgeUnitKind::Summary, "test.atomic.v1", "test.atomic:", 1, 1, 1};

void check(bool condition) {
    if (!condition) throw std::runtime_error("unexpected destination state");
}

struct Interrupted {};
Stage stop_at = Stage::Unit;
bool crash = false;

void interrupt(Stage stage) {
    if (stage != stop_at) return;
    if (crash) std::_Exit(42);
    throw Interrupted{};
}

am::KnowledgeUnitId publish(ed::EpisodeDestination& destination, std::uint8_t ordinal) {
    am::DerivedDirectEvidence evidence{std::string(recipe.id), {{"test.position", {ordinal}, {}}}};
    return destination.publish(recipe, scope, "episode " + std::to_string(ordinal), std::move(evidence), ordinal);
}

template<class T>
void frame(am::Sha256Accumulator& hash, const T& value) {
    std::string_view bytes;
    if constexpr (std::is_same_v<T, std::string>) bytes = value;
    else bytes = {reinterpret_cast<const char*>(&value), sizeof(value)};
    hash.update(std::to_string(bytes.size()) + ":");
    hash.update(bytes);
}

// Compare every persisted logical row, including the allocator, secondary indexes
// and all four projection/publication rows. Never compare MDBX pages or lock files.
template<class Key, class Value>
void snapshot(const std::shared_ptr<am::MdbxStorageContext>& context, const char* suffix, std::size_t count) {
    mdbxc::KeyValueTable<Key, Value> table(context->connection(), std::string("atomic_") + suffix);
    std::vector<std::pair<Key, Value>> rows;
    table.load(rows);
    check(rows.size() == count);
    am::Sha256Accumulator hash;
    for (const auto& pair : rows) {
        frame(hash, pair.first);
        frame(hash, pair.second);
    }
    constexpr char alphabet[] = "0123456789abcdef";
    std::cout << suffix << ' ' << count << ' ';
    for (auto byte : hash.finish()) std::cout << alphabet[byte >> 4U] << alphabet[byte & 15U];
    std::cout << '\n';
}

void verify(const std::shared_ptr<am::MdbxStorageContext>& context, ed::EpisodeDestination& destination,
    std::size_t count) {
    am::mdbx_detail::DestinationReadBudget remaining{18, 65536, 65536};
    for (std::uint64_t i = 1; i <= 2; ++i) {
        const auto row = destination.read(recipe, scope, am::KnowledgeUnitId{i}, remaining);
        if (i > count) check(row.status == Status::NotFound && !row.episode);
        else check(row.status == Status::Historical && row.episode &&
            row.episode->request.body == "episode " + std::to_string(i));
    }
    snapshot<std::uint64_t, std::string>(context, "ku_typed_v1", count);
    snapshot<std::uint64_t, std::string>(context, "ku_typed_v1_used", count);
    snapshot<std::string, std::string>(context, "ku_typed_v1_meta", 2);
    snapshot<std::string, std::uint64_t>(context, "ku_typed_v1_kind", count);
    snapshot<std::string, std::uint64_t>(context, "ku_typed_v1_content", count);
    snapshot<std::string, std::string>(context, "unit_projections", 4 * count);
}
} // namespace

int main(int argc, char** argv) try {
    check(argc == 3 || argc == 4);
    const std::string_view mode = argv[1];
    const std::filesystem::path root{argv[2]};
    check(std::filesystem::is_regular_file(root / "episode-test.marker"));
    mdbxc::Config config;
    config.pathname = (root / "destination.mdbx").string();
    config.relative_to_exe = false;
    config.no_subdir = true;
    config.max_dbs = 16;
    const auto context = am::MdbxStorageContext::attach(mdbxc::Connection::create(config));
    if (mode == "throw" || mode == "crash") {
        check(argc == 4);
        const std::string_view point = argv[3];
        if (point == "unit") stop_at = Stage::Unit;
        else if (point == "projection") stop_at = Stage::Projection;
        else if (point == "body") stop_at = Stage::Body;
        else if (point == "manifest") stop_at = Stage::Manifest;
        else if (point == "marker") stop_at = Stage::Marker;
        else throw std::invalid_argument("unknown interruption stage");
        crash = mode == "crash";
        ed::EpisodeDestination target(context, "atomic", interrupt);
        try {
            (void)publish(target, 2);
        } catch (const Interrupted&) {
            verify(context, target, 1);
            return 0;
        }
        throw std::runtime_error("interruption not reached");
    }
    ed::EpisodeDestination target(context, "atomic");
    if (mode == "init") check(publish(target, 1).value() == 1);
    else if (mode == "lost-ack") {
        check(publish(target, 2).value() == 2);
        std::_Exit(43);
    } else if (mode == "replay") check(publish(target, 2).value() == 2);
    else check(mode == "one" || mode == "two");
    verify(context, target, (mode == "two" || mode == "replay") ? 2 : 1);
    return 0;
} catch (const std::exception& error) {
    std::cerr << "episode destination: " << error.what() << '\n';
    return 1;
}
