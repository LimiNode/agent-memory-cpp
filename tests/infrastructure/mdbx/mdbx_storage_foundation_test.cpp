#include <agent_memory/infrastructure/mdbx/MdbxComponentStore.hpp>
#include <agent_memory/infrastructure/mdbx/MdbxReverseIndex.hpp>
#include <agent_memory/storage/CompositeKey.hpp>

#include <chrono>
#include <filesystem>
#include <iostream>
#include <random>
#include <stdexcept>
#include <string_view>
#include <utility>

#ifndef AGENT_MEMORY_HAS_MDBX
#   error "AGENT_MEMORY_HAS_MDBX must be defined by the agent_memory target"
#endif

#if !AGENT_MEMORY_HAS_MDBX
#   error "MDBX storage foundation test requires AGENT_MEMORY_ENABLE_MDBX=ON"
#endif

namespace {

    int fail(std::string_view message) {
        std::cerr << message << '\n';
        return 1;
    }

    std::filesystem::path test_database_path() {
        const auto now = std::chrono::steady_clock::now().time_since_epoch().count();
        const auto random_suffix = std::random_device{}();
        return std::filesystem::temp_directory_path() / (
            "agent_memory_mdbx_storage_foundation_"
            + std::to_string(now) + "_" + std::to_string(random_suffix) + ".mdbx"
        );
    }

    class DatabaseFileCleanup final {
    public:
        explicit DatabaseFileCleanup(std::filesystem::path path)
            : m_path(std::move(path)) {}

        ~DatabaseFileCleanup() {
            std::error_code error;
            std::filesystem::remove(m_path, error);
        }

        [[nodiscard]] const std::filesystem::path& path() const noexcept {
            return m_path;
        }

    private:
        std::filesystem::path m_path;
    };

    agent_memory::ComponentTypeRegistry make_registry() {
        return agent_memory::ComponentTypeRegistry({
            {
                agent_memory::ComponentKind::UsageStats,
                "agent_memory.component.usage_stats",
                "agent_memory.codec.test.v1",
                1
            },
            {
                agent_memory::ComponentKind::Temporal,
                "agent_memory.component.temporal",
                "agent_memory.codec.test.v1",
                1
            }
        });
    }

    agent_memory::TypedComponentValue usage_value(std::uint8_t marker) {
        return agent_memory::TypedComponentValue{
            "agent_memory.component.usage_stats",
            "agent_memory.codec.test.v1",
            1,
            {marker, 0, 255}
        };
    }

    agent_memory::TypedComponentValue temporal_value(std::uint8_t marker) {
        return agent_memory::TypedComponentValue{
            "agent_memory.component.temporal",
            "agent_memory.codec.test.v1",
            1,
            {marker}
        };
    }

    std::vector<std::uint8_t> reverse_key() {
        return agent_memory::encode_composite_key({
            agent_memory::CompositeKeyPart::text("scope:alpha"),
            agent_memory::CompositeKeyPart::text("tag:retrieval")
        });
    }

} // namespace

int main() {
    const DatabaseFileCleanup database_file{test_database_path()};
    const DatabaseFileCleanup foreign_database_file{test_database_path()};
    const auto database_path = database_file.path().string();
    const auto key = reverse_key();
    const agent_memory::KnowledgeUnitId unit_id{42};

    {
        agent_memory::MdbxStorageEnvironment environment({database_path, 16, false});
        agent_memory::MdbxComponentStore components(
            environment, make_registry(), "unit_components"
        );
        agent_memory::MdbxReverseIndex index(environment, "knowledge_units_by_kind");

        {
            agent_memory::MdbxMultiTableWriter writer(environment);
            components.set(
                agent_memory::ComponentKind::UsageStats, unit_id, usage_value(7), writer
            );
            components.set(
                agent_memory::ComponentKind::Temporal, unit_id, temporal_value(9), writer
            );
            if(!index.add(key, unit_id, writer) || index.add(key, unit_id, writer)) {
                return fail("reverse index must insert exactly one idempotent posting");
            }
            writer.commit();
        }

        const auto usage = components.find(agent_memory::ComponentKind::UsageStats, unit_id);
        const auto temporal = components.find(agent_memory::ComponentKind::Temporal, unit_id);
        if(
            !usage || !temporal || usage->payload != usage_value(7).payload
            || temporal->payload != temporal_value(9).payload
        ) {
            return fail("physical component key must preserve separate tags for one unit");
        }

        const auto usage_ids = components.list_unit_ids(agent_memory::ComponentKind::UsageStats);
        if(usage_ids.size() != 1 || usage_ids.front() != unit_id) {
            return fail("component tag scan must return the matching unit id");
        }

        if(index.find(key) != std::vector<agent_memory::KnowledgeUnitId>{unit_id}) {
            return fail("reverse index must return committed postings");
        }

        try {
            components.set(
                agent_memory::ComponentKind::UsageStats,
                agent_memory::KnowledgeUnitId{43},
                temporal_value(1)
            );
            return fail("component store must reject a mismatched stable type id");
        } catch(const std::invalid_argument&) {
        }

        {
            agent_memory::MdbxMultiTableWriter writer(environment);
            components.set(
                agent_memory::ComponentKind::UsageStats,
                agent_memory::KnowledgeUnitId{99},
                usage_value(3),
                writer
            );
            if(!index.add(key, agent_memory::KnowledgeUnitId{99}, writer)) {
                return fail("rollback fixture must stage a new reverse-index posting");
            }
            writer.rollback();
        }

        if(
            components.find(agent_memory::ComponentKind::UsageStats, agent_memory::KnowledgeUnitId{99})
            || index.find(key).size() != 1
        ) {
            return fail("one unfinished writer must roll back all coordinated table changes");
        }

        {
            agent_memory::MdbxMultiTableWriter writer(environment);
            components.set(
                agent_memory::ComponentKind::UsageStats,
                agent_memory::KnowledgeUnitId{100},
                usage_value(4),
                writer
            );
            if(!index.add(key, agent_memory::KnowledgeUnitId{100}, writer)) {
                return fail("destructor rollback fixture must stage a new reverse-index posting");
            }
        }

        if(
            components.find(agent_memory::ComponentKind::UsageStats, agent_memory::KnowledgeUnitId{100})
            || index.find(key).size() != 1
        ) {
            return fail("destroyed unfinished writer must roll back every coordinated change");
        }

        agent_memory::MdbxStorageEnvironment foreign_environment({
            foreign_database_file.path().string(), 16, false
        });
        agent_memory::MdbxMultiTableWriter foreign_writer(foreign_environment);
        try {
            components.set(
                agent_memory::ComponentKind::UsageStats,
                agent_memory::KnowledgeUnitId{101},
                usage_value(5),
                foreign_writer
            );
            return fail("component store must reject a writer from another environment");
        } catch(const std::invalid_argument&) {
        }
        try {
            static_cast<void>(index.add(key, agent_memory::KnowledgeUnitId{101}, foreign_writer));
            return fail("reverse index must reject a writer from another environment");
        } catch(const std::invalid_argument&) {
        }
        foreign_writer.rollback();
    }

    {
        agent_memory::MdbxStorageEnvironment environment({database_path, 16, false});
        agent_memory::MdbxComponentStore components(
            environment, make_registry(), "unit_components"
        );
        agent_memory::MdbxReverseIndex index(environment, "knowledge_units_by_kind");

        const auto usage = components.find(agent_memory::ComponentKind::UsageStats, unit_id);
        if(!usage || usage->payload != usage_value(7).payload || index.find(key).size() != 1) {
            return fail("committed foundation data must survive an MDBX reopen");
        }

        agent_memory::MdbxMultiTableWriter writer(environment);
        if(index.remove_all_for(unit_id, writer) != 1) {
            return fail("reverse-index maintenance removal must erase each matching posting");
        }
        if(!components.erase(agent_memory::ComponentKind::Temporal, unit_id, writer)) {
            return fail("component erase must remove one exact physical key");
        }
        writer.commit();

        if(index.find(key).size() != 0 || components.find(agent_memory::ComponentKind::Temporal, unit_id)) {
            return fail("committed coordinated erase must be visible across both adapters");
        }
    }

    return 0;
}
