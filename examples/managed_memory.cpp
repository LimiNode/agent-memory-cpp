#include <agent_memory/storage/ManagedMemoryFacade.hpp>

#include <iostream>

int main() {
    using namespace agent_memory;

    InMemoryCanonicalContentStore content;
    if(!content.create_document(CanonicalDocumentRevision{
        DocumentId{"project-memory"}, 0, Metadata{}, {
            ContentBlock{ContentBlockId{"human"}, 1, ContentBlockKind::Heading,
                         std::nullopt, "Human"},
            ContentBlock{ContentBlockId{"preferences"}, 1, ContentBlockKind::Paragraph,
                         std::nullopt, "Uses C++17."}
        }
    })) {
        return 1;
    }

    AllowAllManagedMemoryAccessPolicy policy;
    ManagedMemoryFacade memory(content, content, policy, "agent-a");
    const ManagedMemoryKey key{"project", "preferences"};
    const auto binding = memory.bind(
        key, DocumentId{"project-memory"}, ContentBlockId{"preferences"});
    if(!binding.succeeded()) {
        return 1;
    }

    const auto updated = memory.append(
        key, binding.reference->document_revision,
        " Review is required.", "preference-review");
    if(!updated.succeeded()) {
        return 1;
    }

    const auto current = memory.read(key);
    if(!current.block) {
        return 1;
    }
    std::cout << current.block->text << "\n";
    return 0;
}
