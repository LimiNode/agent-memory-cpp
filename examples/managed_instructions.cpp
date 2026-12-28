// Public C++17 application example. See guides/managed-instructions.md.
#include <agent_memory/infrastructure/mdbx/MdbxCanonicalContentStore.hpp>
#include <agent_memory/infrastructure/mdbx/MdbxDurableRecordStore.hpp>
#include <agent_memory/infrastructure/mdbx/MdbxPromptAssemblyProfileStorage.hpp>
#include <agent_memory/storage/ManagedMemoryFacade.hpp>
#include <mdbx_containers/common.hpp>

#include <algorithm>
#include <charconv>
#include <cstdio>
#include <cstdint>
#include <filesystem>
#include <iostream>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>

#ifdef _WIN32
#include <fcntl.h>
#include <io.h>
#endif

namespace {
namespace am = agent_memory;
namespace ex = am::experimental;
using Journal = ex::MdbxDurableRecordStore;
using Head = am::RecordStreamHead;
using Number = std::uint64_t;
const am::DocumentId instructions{"development"};
const am::ContentBlockId section{"build"}, rule{"required"}, label{"consumer"}, decoy{"quote"};
const am::ManagedMemoryKey key{"project", "preferences"};
const am::ScopeId scope{"development"};
const am::RecordPayloadProfile schema{"approved-instructions", 1};

struct Refusal { const char* status; };

void require(bool ok, const char* status = "Unavailable") {
    if(!ok) {
        throw Refusal{status};
    }
}

Number number(std::string_view text, int base = 10) {
    Number result{};
    const auto end = text.data() + text.size();
    const auto parsed = std::from_chars(text.data(), end, result, base);
    require(parsed.ec == std::errc{} && parsed.ptr == end, "Invalid");
    return result;
}

Head head(Journal& journal, const std::string& stream) {
    const auto result = journal.head({scope, stream});
    require(result.status == am::RecordReadStatus::Found && result.head);
    return *result.head;
}

void publish(Journal& journal, const Head& target, const std::string& payload,
             const Head* approval = nullptr) {
    const am::ByteBuffer bytes(payload.begin(), payload.end());
    const auto digest = am::digest_record_payload(schema, {bytes.data(), bytes.size()});
    const auto id = target.stream.name + "/" + std::to_string(target.next_sequence);
    am::RecordBatch batch{{scope, id}, {target}, {
        {{target.stream, target.next_sequence}, digest, bytes, target.last_digest}}};
    if(approval) {
        batch.expected_heads.push_back(*approval);
    }
    const auto status = journal.append_batch(batch);
    require(status != am::RecordMutationStatus::Conflict, "Conflict");
    require(status == am::RecordMutationStatus::Committed, "Unknown");
}

// The application pins a fixed document, profile ID, renderer and literal block.
// All variable receipt fields are unsigned decimals or compiler-owned hex digests.
struct Selection {
    Number document = 0;
    Number block = 0;
    Number profile = 0;
    std::string text_digest;
    std::string config_digest;
};

std::string evidence(const Selection& approved) {
    return std::to_string(approved.document) + " " + std::to_string(approved.block) + " " +
        std::to_string(approved.profile) + " " + approved.text_digest + " " + approved.config_digest;
}

Selection approved_selection(Journal& journal, const am::RecordStoreIdentity& identity, const Head& grant) {
    require(grant.next_sequence > 1, "Denied");
    const auto item = journal.read_qualified({identity, {grant.stream, grant.next_sequence - 1}});
    require(item.status == am::RecordReadStatus::Found && item.record);
    const auto& row = item.record->envelope;
    require(row.content_digest.profile == schema && row.content_digest == grant.last_digest);
    const std::string payload(row.canonical_payload.begin(), row.canonical_payload.end());
    require(payload != "revoked", "Denied");
    Selection result;
    std::istringstream input(payload);
    require(bool(input >> result.document >> result.block >> result.profile >>
                 result.text_digest >> result.config_digest) && payload == evidence(result));
    return result;
}

am::PromptAssemblyProfile profile(Number revision) {
    am::PromptAssemblyProfile result;
    result.profile_id = "instructions";
    result.revision = revision;
    result.default_enabled = false;
    am::PromptBlockSelection parent, literal, context, quote;
    parent.block_id = section;
    parent.enabled = revision != 3;
    literal.block_id = rule;
    literal.required = true;
    literal.control_instruction = true;
    context.block_id = label;
    context.enabled = revision == 2;
    context.allow_templates = true;
    quote.block_id = decoy;
    quote.enabled = revision == 3;
    result.selections = {parent, literal, context, quote};
    return result;
}

// The trusted publisher prepares immutable artifacts without activating them.
void prepare(am::MdbxCanonicalContentStore& content, am::IPromptAssemblyProfileStorage& profiles) {
    const std::string first = "Use C++17.";
    require(content.create_document({instructions, 0, am::Metadata{}, {
        {section, 1, am::ContentBlockKind::Heading, std::nullopt, "Build policy"},
        {rule, 1, am::ContentBlockKind::Paragraph, section, first},
        {label, 1, am::ContentBlockKind::Paragraph, std::nullopt, "For {{consumer}}."},
        {decoy, 1, am::ContentBlockKind::Paragraph, std::nullopt, first}
    }}));
    am::AllowAllManagedMemoryAccessPolicy publisher;
    am::ManagedMemoryFacade memory(content, content, publisher, "publisher");
    require(memory.bind(key, instructions, rule).succeeded());
    require(memory.append(key, 0, " Verify the installed SDK.", "add-check").succeeded());
    require(memory.replace(key, 1, "Unapproved draft").succeeded());
    for(const auto revision : {1U, 2U, 3U}) {
        profiles.put_profile(profile(revision));
    }
}

am::CompiledPrompt compile(am::MdbxCanonicalContentStore& content, am::IPromptAssemblyProfileStorage& profiles,
                           const std::string& consumer, const Selection& expected, bool omit_binding = false) {
    const auto source = content.read_revision(instructions, expected.document);
    const auto policy = profiles.find_profile("instructions", expected.profile);
    require(source && policy && policy->renderer_revision == "prompt-renderer-v1");
    const auto control = content.read_block(instructions, rule, expected.document);
    require(control && !control->text.empty() && control->revision == expected.block, "WrongControl");
    const auto literal = std::find_if(policy->selections.begin(), policy->selections.end(),
        [](const auto& selection) { return selection.block_id == rule; });
    require(literal != policy->selections.end() && literal->control_instruction && literal->required &&
            !literal->allow_templates, "WrongControl");
    am::PromptRenderContext context;
    context.consumer_profile = consumer;
    if(!omit_binding) {
        context.bindings.emplace("consumer", am::PromptTemplateBinding{
            "consumer", consumer, am::PromptBindingTrust::TrustedControl});
    }
    auto result = am::compile_prompt(*source, *policy, context);
    require(result.succeeded(), "CompileRefused");
    const auto& manifest = result.prompt->manifest;
    require(manifest.document_id == instructions && manifest.document_revision == expected.document &&
            manifest.profile_id == policy->profile_id && manifest.profile_revision == expected.profile);
    const auto& included = manifest.included_block_revisions;
    require(std::any_of(included.begin(), included.end(), [&](const auto& block) {
        return block.block_id == rule && block.block_revision == expected.block;
    }), "RequiredMissing");
    return std::move(*result.prompt);
}

std::string run(int argc, char** argv) {
    require(argc >= 5, "Invalid");
    const std::string path = argv[1], actor = argv[3], command = argv[4];
    const std::string_view incarnation = argv[2];
    const bool create = command == "init";
    const bool publisher = actor == "publisher";
    require(publisher || ((actor == "builder" || actor == "reviewer") && command == "deliver"), "Denied");
    require(incarnation.size() == 32 && (create ? !std::filesystem::exists(path) :
            std::filesystem::is_regular_file(path)));
    mdbxc::Config config;
    config.pathname = path;
    config.no_subdir = true;
    config.relative_to_exe = false;
    config.page_size = 4096;
    config.max_dbs = 64;
    ex::MdbxDurableRecordOptions options;
    options.table_prefix = "approvals";
    options.identity.logical_store = {"instructions", "local", "project", "approvals", std::nullopt, {Number{1}}};
    for(std::size_t i = 0; i < options.identity.incarnation.size(); ++i) {
        options.identity.incarnation[i] = static_cast<std::uint8_t>(number(incarnation.substr(i * 2, 2), 16));
    }
    options.limits.scope = scope;
    options.companion_peak_dbis = 6;
    options.context = am::MdbxStorageContext::attach(mdbxc::Connection::create(config));
    Journal journal(options, create ? ex::RecordProfileOpenMode::CreateOnly : ex::RecordProfileOpenMode::ExistingOnly);
    am::MdbxCanonicalContentStoreOptions canonical;
    canonical.context = options.context;
    canonical.table_prefix = "instructions";
    am::MdbxCanonicalContentStore content(canonical);
    am::MdbxPromptAssemblyProfileStorageOptions storage;
    storage.context = options.context;
    storage.table_prefix = "profiles";
    am::MdbxPromptAssemblyProfileStorage profiles(storage);
    if(create) {
        prepare(content, profiles);
        return "Prepared";
    }

    require(argc >= 6, "Invalid");
    const std::string consumer = argv[5];
    require((consumer == "builder" || consumer == "reviewer") &&
            (publisher || actor == consumer), "Denied");
    const auto grant = head(journal, "grant/" + consumer);
    if(publisher) {
        require(argc >= 7 && number(argv[6]) == grant.next_sequence - 1, "Conflict");
        if(command == "revoke") {
            publish(journal, grant, "revoked");
            return "Revoked";
        }
        require(command == "approve" && argc == 10, "Invalid");
        Selection chosen{number(argv[7]), number(argv[8]), number(argv[9]), {}, {}};
        const auto candidate = compile(content, profiles, consumer, chosen);
        chosen.text_digest = candidate.manifest.text_digest;
        chosen.config_digest = candidate.manifest.configuration_digest;
        publish(journal, grant, evidence(chosen));
        return "Approved";
    }

    require(argc == 8 || argc == 9, "Invalid");
    const auto budget = number(argv[6]);
    require(number(argv[7]) == grant.next_sequence - 1, "Conflict");
    const std::string mode = argc == 9 ? argv[8] : "";
    const auto selected = approved_selection(journal, options.identity, grant);
    const auto compiled = compile(content, profiles, consumer, selected, mode == "missing");
    require(compiled.manifest.text_digest == selected.text_digest &&
            compiled.manifest.configuration_digest == selected.config_digest, "Changed");

    // No instruction bytes leave before final admission. The optional switches
    // exercise stale policy and a downstream filter that clipped the result.
    std::string outgoing = compiled.text;
    if(mode == "trim" && !outgoing.empty()) {
        outgoing.pop_back();
    }
    require(outgoing.size() <= budget, "BudgetExceeded");
    require(outgoing == compiled.text, "Changed");
    if(mode == "barrier") {
        std::cout << "ready" << std::endl;
        std::string line;
        require(std::getline(std::cin, line) && line == "go");
    }
    const auto handoffs = head(journal, "handoff/" + consumer);
    publish(journal, handoffs, evidence(selected), &grant);
    return "Handoff " + consumer + " document=" + std::to_string(selected.document) +
        " block=" + std::to_string(selected.block) + " profile=" + std::to_string(selected.profile) +
        " sequence=" + std::to_string(handoffs.next_sequence) + "\n" + outgoing;
}
} // namespace

int main(int argc, char** argv) try {
#ifdef _WIN32
    // Preserve the approved bytes on a pipe. CRT text mode expands LF to CRLF.
    require(_setmode(_fileno(stdout), _O_BINARY) != -1);
#endif
    std::cout << run(argc, argv) << '\n';
    return std::cout.flush() ? 0 : 2;
} catch(const Refusal& failure) {
    std::cout << failure.status << '\n';
    return 0;
} catch(const ex::RecordProfileError&) {
    std::cout << "Unavailable\n";
    return 0;
} catch(const std::exception& error) {
    std::cerr << "instructions: " << error.what() << '\n';
    return 2;
}
