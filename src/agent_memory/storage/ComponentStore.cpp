#include "ComponentStore.hpp"

#include <stdexcept>
#include <utility>

namespace agent_memory {

    namespace {

        bool is_nonempty_descriptor(const ComponentTypeDescriptor& descriptor) noexcept {
            return is_valid_component_kind(descriptor.kind)
                && !descriptor.type_id.empty()
                && !descriptor.codec_id.empty()
                && descriptor.schema_version != 0;
        }

    } // namespace

    ComponentTypeRegistry::ComponentTypeRegistry(
        std::vector<ComponentTypeDescriptor> descriptors
    ) {
        if(descriptors.empty()) {
            throw std::invalid_argument("Component type registry must not be empty");
        }

        for(auto& descriptor : descriptors) {
            if(!is_nonempty_descriptor(descriptor)) {
                throw std::invalid_argument("Component type descriptor is invalid");
            }
            if(!m_descriptors.emplace(descriptor.kind, std::move(descriptor)).second) {
                throw std::invalid_argument("Component type registry contains a duplicate kind");
            }
        }
    }

    const ComponentTypeDescriptor* ComponentTypeRegistry::find(ComponentKind kind) const noexcept {
        const auto iterator = m_descriptors.find(kind);
        return iterator == m_descriptors.end() ? nullptr : &iterator->second;
    }

    bool ComponentTypeRegistry::accepts(
        ComponentKind kind,
        const TypedComponentValue& value
    ) const noexcept {
        const auto* descriptor = find(kind);
        return descriptor != nullptr
            && is_valid_typed_component_value(value)
            && descriptor->type_id == value.type_id
            && descriptor->codec_id == value.codec_id
            && descriptor->schema_version == value.schema_version;
    }

    bool is_valid_component_kind(ComponentKind kind) noexcept {
        const auto numeric = static_cast<std::uint16_t>(kind);
        return numeric >= static_cast<std::uint16_t>(ComponentKind::UsageStats)
            && numeric <= static_cast<std::uint16_t>(ComponentKind::DecisionSelection);
    }

    bool is_valid_typed_component_value(const TypedComponentValue& value) noexcept {
        return !value.type_id.empty() && !value.codec_id.empty() && value.schema_version != 0;
    }

    IComponentStore::~IComponentStore() = default;

} // namespace agent_memory
