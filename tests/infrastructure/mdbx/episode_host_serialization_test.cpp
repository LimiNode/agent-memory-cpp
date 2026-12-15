#include <agent_memory/infrastructure/mdbx/MdbxConversationEpisodeMemory.hpp>
#include <agent_memory/infrastructure/mdbx/MdbxConversationImportSink.hpp>
#include <agent_memory/infrastructure/mdbx/MdbxKnowledgeUnitTypedStore.hpp>
#include <mdbx_containers/common.hpp>

#include "conversation_process_harness.hpp"

#include <functional>
#include <optional>
#include <string_view>
#ifndef _WIN32
#include <sys/file.h>
#endif

namespace {
namespace am = agent_memory;
namespace ex = am::experimental;
namespace process = conversation_process_test;
constexpr std::uint64_t kMapUpper = 64U * 1024U * 1024U;
constexpr std::uint64_t kMapGrowth = 1024U * 1024U;
const am::ConversationStoreAccess kAccess{am::ScopeId{"host-scope"}, "frozen-host-policy"};

void require(bool ok, const char* message) {
    if(!ok) throw std::runtime_error(message);
}

/// Reference trusted-host admission, not a library lease or an ACL engine.
/// All writers in this fixture acquire this exact logical-owner lock first.
class OwnerGuard final {
public:
    explicit OwnerGuard(const std::filesystem::path& path) {
#ifdef _WIN32
        m_handle = CreateFileW(path.c_str(), GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE,
            nullptr, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
        if(m_handle == INVALID_HANDLE_VALUE) throw std::runtime_error("owner file unavailable");
        OVERLAPPED operation{};
        m_owned = LockFileEx(m_handle, LOCKFILE_EXCLUSIVE_LOCK | LOCKFILE_FAIL_IMMEDIATELY, 0, 1, 0, &operation) != 0;
        if(!m_owned && GetLastError() != ERROR_LOCK_VIOLATION) {
            CloseHandle(m_handle);
            m_handle = INVALID_HANDLE_VALUE;
            throw std::runtime_error("owner lock unavailable");
        }
#else
        m_handle = open(path.c_str(), O_CREAT | O_RDWR | O_CLOEXEC, 0600);
        if(m_handle < 0) throw std::runtime_error("owner file unavailable");
        m_owned = flock(m_handle, LOCK_EX | LOCK_NB) == 0;
        if(!m_owned && errno != EWOULDBLOCK && errno != EAGAIN) {
            close(m_handle);
            m_handle = -1;
            throw std::runtime_error("owner lock unavailable");
        }
#endif
    }
    ~OwnerGuard() {
#ifdef _WIN32
        if(m_handle != INVALID_HANDLE_VALUE) {
            if(m_owned) { OVERLAPPED operation{}; UnlockFileEx(m_handle, 0, 1, 0, &operation); }
            CloseHandle(m_handle);
        }
#else
        if(m_handle >= 0) { if(m_owned) flock(m_handle, LOCK_UN); close(m_handle); }
#endif
    }
    OwnerGuard(const OwnerGuard&) = delete;
    OwnerGuard& operator=(const OwnerGuard&) = delete;
    [[nodiscard]] bool owned() const noexcept { return m_owned; }
private:
    bool m_owned = false;
#ifdef _WIN32
    HANDLE m_handle = INVALID_HANDLE_VALUE;
#else
    int m_handle = -1;
#endif
};

struct Scratch final {
    std::filesystem::path directory;
    Scratch() {
        const auto nonce = std::chrono::steady_clock::now().time_since_epoch().count();
        for(unsigned i = 0; i != 64; ++i) {
            auto path = std::filesystem::temp_directory_path() /
                ("am-episode-host-" + std::to_string(nonce) + "-" + std::to_string(i));
            if(std::filesystem::create_directory(path)) { directory = std::move(path); return; }
        }
        throw std::runtime_error("cannot create host fixture");
    }
    ~Scratch() {
        std::error_code ignored;
        for(const auto* name : {"host.mdbx", "host.mdbx-lck", "owner-A.lock", "owner-B.lock"})
            std::filesystem::remove(directory / name, ignored);
        std::filesystem::remove(directory, ignored);
    }
};

/// Pauses only after an owning source read has released its native transaction.
class PausedHistory final : public am::IConversationHistory {
public:
    PausedHistory(const am::IConversationHistory& source, bool on_fold, std::function<void()> checkpoint)
        : m_source(source), m_on_fold(on_fold), m_checkpoint(std::move(checkpoint)) {}
    am::ConversationReadResult read_exact(const am::ConversationStoreAccess& access, const am::EntryRef& ref,
        const am::ConversationReadLimits& limits) const override {
        auto result = m_source.read_exact(access, ref, limits);
        if(!m_on_fold) pause();
        return result;
    }
    am::ConversationReadResult read_history(const am::ConversationStoreAccess& access, const am::ConversationRef& ref,
        const am::ConversationReadLimits& limits,
        const std::optional<am::ConversationContinuation>& continuation) const override {
        return m_source.read_history(access, ref, limits, continuation);
    }
    am::ConversationReadResult read_current(const am::ConversationStoreAccess& access, const am::ConversationRef& ref,
        const am::ConversationReadLimits& limits,
        const std::optional<am::ConversationContinuation>& continuation) const override {
        auto result = m_source.read_current(access, ref, limits, continuation);
        if(m_on_fold) pause();
        return result;
    }
private:
    void pause() const {
        if(!m_fired && m_checkpoint) { m_fired = true; m_checkpoint(); }
    }
    const am::IConversationHistory& m_source;
    bool m_on_fold;
    std::function<void()> m_checkpoint;
    mutable bool m_fired = false;
};

/// Actual reference host: mutable source/destination handles never escape a
/// guarded operation. The immutable A/B binding is host config, not user input.
class LocalHost final {
public:
    LocalHost(std::filesystem::path directory, bool other = false) : m_directory(std::move(directory)), m_other(other) {}
    std::string binding() const { return m_other ? "owner-B" : "owner-A"; }
    std::filesystem::path owner_file() const { return m_directory / (binding() + ".lock"); }

    void initialize() const {
        OwnerGuard guard(owner_file());
        require(guard.owned(), "initial owner unavailable");
        auto context = open_context();
        auto sink = am::create_mdbx_conversation_import_sink(context, profile());
        require(sink->create_conversation(kAccess, conversation()).status == am::ConversationWriteStatus::Applied,
            "host source creation failed");
        const auto admitted = sink->import_observation(kAccess, observation("seed", "Orbit host"));
        require(admitted.status == am::ConversationWriteStatus::Applied, "host seed admission failed");
    }

    am::KnowledgeUnitId publish(std::string_view owner, std::function<void()> checkpoint = {}) const {
        require(owner == binding(), "foreign publication binding");
        OwnerGuard guard(owner_file());
        require(guard.owned(), "publication owner unavailable");
        auto context = open_context();
        auto sink = am::open_mdbx_conversation_import_sink(context, profile());
        PausedHistory history(sink->history(), true, std::move(checkpoint));
        ex::MdbxConversationEpisodeMemory memory(context, prefix());
        return memory.publish(history, kAccess, conversation(), {am::EntryId{std::uint64_t{1}}});
    }

    ex::ConversationEpisodeSearchResult query(std::string_view owner, am::KnowledgeUnitId unit,
        std::function<void()> checkpoint = {}) const {
        if(owner != binding()) return {};
        OwnerGuard guard(owner_file());
        if(!guard.owned()) return {};
        auto context = open_context();
        auto sink = am::open_mdbx_conversation_import_sink(context, profile());
        PausedHistory history(sink->history(), false, std::move(checkpoint));
        ex::MdbxConversationEpisodeMemory memory(context, prefix());
        return memory.search(history, kAccess, {unit}, "orbit");
    }

    void change_source() const {
        OwnerGuard guard(owner_file());
        require(guard.owned(), "source owner unavailable");
        auto context = open_context();
        auto sink = am::open_mdbx_conversation_import_sink(context, profile());
        const am::EntryRef ref{conversation(), am::EntryId{std::uint64_t{1}}, am::EventRevision{std::uint64_t{1}}};
        const auto exact = sink->history().read_exact(kAccess, ref);
        require(exact.status == am::ConversationReadStatus::Complete && exact.records.size() == 1,
            "host correction target missing");
        auto envelope = exact.records.front().envelope;
        envelope.metadata.ref.revision = am::EventRevision{std::uint64_t{2}};
        envelope.payload = am::ConversationPayload{am::ConversationMessageCreated{{std::string{"Orbit corrected"}, {}}}};
        require(sink->correct(kAccess, envelope, ref.revision, "host-fixture").status == am::ConversationWriteStatus::Applied,
            "host source correction failed");
    }

    void change_destination(am::KnowledgeUnitId unit) const {
        OwnerGuard guard(owner_file());
        require(guard.owned(), "destination owner unavailable");
        auto context = open_context();
        am::MdbxKnowledgeUnitTypedStoreOptions options;
        options.context = context;
        options.table_prefix = prefix();
        am::MdbxKnowledgeUnitTypedStore typed(options);
        am::KnowledgeUnitMutablePatch patch;
        patch.lifecycle_state = am::KnowledgeUnitLifecycleState::Deprecated;
        (void)typed.update_mutable_fields(unit, patch);
    }

    void unrelated(const std::string& stage) const {
        OwnerGuard guard(owner_file());
        require(guard.owned(), "unrelated owner blocked");
        auto context = open_context();
        auto sink = am::open_mdbx_conversation_import_sink(context, profile());
        const auto created = sink->create_conversation(kAccess, conversation());
        require(created.status == am::ConversationWriteStatus::Applied || created.status == am::ConversationWriteStatus::NoChange,
            "unrelated conversation unavailable");
        const auto admitted = sink->import_observation(kAccess, observation("other-" + stage, "Orbit unrelated"));
        require(admitted.status == am::ConversationWriteStatus::Applied && admitted.ref,
            "unrelated native writer did not commit");
        ex::MdbxConversationEpisodeMemory memory(context, prefix());
        (void)memory.publish(sink->history(), kAccess, conversation(), {admitted.ref->entry});
    }
private:
    std::string prefix() const { return m_other ? "host_b" : "host_a"; }
    am::ConversationRef conversation() const {
        return {"host-profile", am::ConversationId{std::uint64_t{m_other ? 2U : 1U}}};
    }
    am::ConversationDurableProfileOptions profile() const {
        am::ConversationDurableProfileOptions result{
            "host-profile", {16, 256, 8, 1024U * 1024U, 256, 1024U * 1024U}, kMapUpper, kMapGrowth};
        result.other_profile_peak_dbis = 17;
        return result;
    }
    std::shared_ptr<am::MdbxStorageContext> open_context() const {
        mdbxc::Config config;
        config.pathname = (m_directory / "host.mdbx").string();
        config.no_subdir = true;
        config.relative_to_exe = false;
        config.page_size = 4096;
        config.max_dbs = 64;
        config.size_upper = kMapUpper;
        config.growth_step = kMapGrowth;
        return am::MdbxStorageContext::attach(mdbxc::Connection::create(config));
    }
    am::ConversationSourceObservation observation(std::string id, std::string text) const {
        am::ConversationSourceObservation result;
        result.conversation = conversation();
        result.scope = kAccess.scope;
        result.producer = "host-fixture";
        result.source.identity = am::ConversationSourceIdentity::ExternalEvent;
        result.source.event = am::ExternalObjectRef{"fixture", "local", binding(), "message", std::nullopt,
            am::ExternalObjectKey{id}};
        result.source.revision = am::SourceRevisionId{"one"};
        result.source.adapter_recipe = "host-fixture-v1";
        result.source.evidence = {am::ArtifactBindingId{"transcript"}, std::move(id)};
        result.payload = am::ConversationSourceMessage{am::ConversationSourceMessageKind::Created, {std::move(text), {}}};
        return result;
    }
    const std::filesystem::path m_directory;
    const bool m_other;
};

void child(const std::string& mode, const std::filesystem::path& directory,
    const std::string& stage, am::KnowledgeUnitId unit) {
    LocalHost host(directory, mode == "other");
    if(mode == "other") { host.unrelated(stage); process::send_event("COMMITTED"); return; }
    if(mode == "hold") {
        OwnerGuard guard(host.owner_file());
        require(guard.owned(), "child owner unavailable");
        process::send_event("OWNED");
        (void)process::receive_command();
        return;
    }
    require(process::receive_command() == "TRY", "missing deterministic writer admission signal");
    {
        OwnerGuard guard(host.owner_file());
        require(!guard.owned(), "competing writer acquired active logical owner");
    }
    process::send_event("BUSY");
    require(process::receive_command() == "RELEASED", "missing explicit ownership retry admission");
    if(mode == "source") host.change_source();
    else { require(mode == "destination", "unknown child mode"); host.change_destination(unit); }
    process::send_event("COMMITTED");
}

void check(const std::string& executable) {
    const Scratch scratch;
    const LocalHost host(scratch.directory);
    host.initialize();
    auto unit = host.publish(host.binding());
    require(host.query("foreign-owner", unit).status == ex::EpisodeSearchStatus::Unavailable,
        "foreign host binding disclosed a candidate");
    for(const std::string stage : {"source", "destination"}) {
        process::ChildProcess writer(executable, {stage, scratch.directory.string(), stage, std::to_string(unit.value())});
        const auto checkpoint = [&] {
            writer.send("TRY");
            require(writer.receive() == "BUSY", "writer did not observe the held operation guard");
            process::ChildProcess other(executable, {"other", scratch.directory.string(), stage, "0"});
            require(other.receive() == "COMMITTED", "a different logical journal was blocked");
            other.wait_success();
        };
        if(stage == "source") unit = host.publish(host.binding(), checkpoint);
        else {
            const auto view = host.query(host.binding(), unit, checkpoint);
            require(view.status == ex::EpisodeSearchStatus::Complete && view.hits.size() == 1,
                "guarded query did not retain owning evidence");
        }
        writer.send("RELEASED");
        require(writer.receive() == "COMMITTED", "same writer did not commit after guard release");
        writer.wait_success();
        const auto stale = host.query(host.binding(), unit);
        require(stale.status == ex::EpisodeSearchStatus::Complete && stale.hits.empty(),
            "next operation did not observe the source/destination change");
        if(stage == "source") unit = host.publish(host.binding());
    }
    bool injected = false;
    try { (void)host.publish(host.binding(), [] { throw std::runtime_error("injected host checkpoint"); }); }
    catch(const std::runtime_error& error) { injected = std::string_view{error.what()} == "injected host checkpoint"; }
    require(injected, "exception release control did not reach its checkpoint");
    { OwnerGuard released(host.owner_file()); require(released.owned(), "exception leaked host ownership"); }
    process::ChildProcess owner(executable, {"hold", scratch.directory.string(), "hold", "0"});
    require(owner.receive() == "OWNED", "crash owner did not acquire its guard");
    require(host.query(host.binding(), unit).status == ex::EpisodeSearchStatus::Unavailable,
        "busy host returned candidate evidence");
    owner.terminate_and_wait();
    require(host.query(host.binding(), unit).status == ex::EpisodeSearchStatus::Complete,
        "terminated owner retained its OS admission lock");
    std::cout << "trusted-host process serialization, unrelated progress and release controls: PASS\n";
}
} // namespace

int main(int argc, char** argv) try {
    if(argc == 1) check(std::filesystem::absolute(argv[0]).string());
    else {
        require(argc == 5, "usage: host-fixture MODE DIRECTORY STAGE UNIT");
        child(argv[1], argv[2], argv[3], am::KnowledgeUnitId{std::stoull(argv[4])});
    }
    return 0;
} catch(const std::exception& error) { std::cerr << error.what() << '\n'; return 1; }
