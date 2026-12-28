// Public C++17 client for a small shared document. See guides/managed-documents.md.
#include <agent_memory/infrastructure/mdbx/MdbxCanonicalContentStore.hpp>
#include <agent_memory/storage/ManagedMemoryFacade.hpp>
#ifdef _WIN32
#include <mdbx_containers/common.hpp>
#endif

#include <algorithm>
#include <charconv>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <optional>
#include <set>
#include <sstream>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace {
namespace am = agent_memory;
using Id = am::ContentBlockId;
using Kind = am::ContentBlockKind;
using Store = am::MdbxCanonicalContentStore;
using Document = am::CanonicalDocumentRevision;
using Revision = std::uint64_t;
const am::DocumentId document{"workspace"};
const Id decision{"adr"}, condition{"condition"}, mark{"condition-check"};
constexpr std::size_t max_blocks = 64;
constexpr std::size_t max_text = 512;

struct Refusal { const char* status; };

void require(bool ok, const char* status = "Invalid") {
    if(!ok) {
        throw Refusal{status};
    }
}

Revision number(std::string_view input) {
    Revision value{};
    require(!input.empty());
    const auto parsed = std::from_chars(input.data(), input.data() + input.size(), value);
    require(parsed.ec == std::errc{} && parsed.ptr == input.data() + input.size());
    return value;
}

Id identifier(const std::string& value) {
    require(!value.empty() && value.size() <= 48 &&
            value.find_first_not_of("abcdefghijklmnopqrstuvwxyz0123456789-") == std::string::npos);
    return Id{value};
}

const am::ContentBlock& find(const Document& doc, const Id& id) {
    const auto it = std::find_if(doc.blocks.begin(), doc.blocks.end(),
        [&](const am::ContentBlock& b) { return b.id == id; });
    require(it != doc.blocks.end(), "NotFound");
    return *it;
}

std::string locator(Revision at, const am::ContentBlock& b) {
    return document.value() + "@" + std::to_string(at) + "/" + b.id.value() + "@" + std::to_string(b.revision);
}

// Input is one UTF-8 line, without ASCII control characters or normalization guesses.
std::string checked(std::string text) {
    require(!text.empty() && text.size() <= max_text);
    for(std::size_t i = 0; i < text.size();) {
        const auto first = static_cast<unsigned char>(text[i++]);
        if(first < 0x80) {
            require(first >= 0x20 && first != 0x7f);
            continue;
        }
        require(first >= 0xc2 && first <= 0xf4);
        const std::size_t count = first <= 0xdf ? 1 : first <= 0xef ? 2 : 3;
        require(count <= text.size() - i);
        const auto second = static_cast<unsigned char>(text[i]);
        require(!(first == 0xe0 && second < 0xa0) && !(first == 0xed && second >= 0xa0) &&
                !(first == 0xf0 && second < 0x90) && !(first == 0xf4 && second >= 0x90));
        for(std::size_t j = 0; j < count; ++j) {
            require((static_cast<unsigned char>(text[i++]) & 0xc0) == 0x80);
        }
    }
    return text;
}

Document parse(const std::string& path) {
    constexpr std::size_t limit = 32 * 1024;
    std::ifstream input(std::filesystem::u8path(path), std::ios::binary);
    require(input.is_open());
    std::string bytes(limit + 1, '\0');
    input.read(bytes.data(), static_cast<std::streamsize>(bytes.size()));
    require(input.eof() && !input.bad());
    bytes.resize(static_cast<std::size_t>(input.gcount()));
    std::istringstream lines(bytes);
    Document doc{document, 0, {}, {}};
    std::optional<Id> root, heading;
    std::set<Id> seen{mark};
    for(std::string line; std::getline(lines, line);) {
        if(!lines.eof() && !line.empty() && line.back() == '\r') {
            line.pop_back();
        }
        if(line.empty()) continue;
        const bool top = line.compare(0, 2, "# ") == 0;
        const bool nested = line.compare(0, 3, "## ") == 0;
        const bool bullet = line.compare(0, 2, "- ") == 0;
        require(top || (root && (nested || bullet)));
        const auto pos = line.find(": ");
        const std::size_t offset = nested ? 3 : 2;
        require(pos != std::string::npos && pos > offset);
        const Id id = identifier(line.substr(offset, pos - offset));
        require(seen.insert(id).second && doc.blocks.size() < max_blocks - 1);
        const auto parent = top ? std::optional<Id>{} : nested ? root : heading;
        doc.blocks.push_back({id, 1, bullet ? Kind::Paragraph : Kind::Heading, parent,
                              checked(line.substr(pos + 2))});
        if(top) root = id;
        if(!bullet) heading = id;
    }
    for(const auto* name : {"adr", "backlog", "done"}) {
        const Id id{name};
        const auto& b = find(doc, id);
        require(b.kind == Kind::Heading && !b.parent_id);
    }
    for(const auto* name : {"date", "condition", "rationale", "alternative", "consequences",
                            "status", "reason", "successor"}) {
        const Id id{name};
        const auto& b = find(doc, id);
        require(b.parent_id == decision && b.kind == Kind::Paragraph);
    }
    return doc;
}

std::string escaped(std::string_view text) {
    std::string out;
    for(char c : text) {
        if(c == '<') out += "&lt;";
        else if(c == '>') out += "&gt;";
        else if(c == '&') out += "&amp;";
        else out += c;
    }
    return out;
}

// An application check, not an endorsement of the document or external effects.
std::string checked_condition(const Store& store, const Document& doc) {
    const auto proof = store.read_block(document, mark, doc.revision);
    if(!proof) return "Unchecked";
    constexpr std::string_view prefix = "reviewer workspace@";
    const auto slash = proof->text.find('/');
    require(proof->parent_id == decision && proof->text.compare(0, prefix.size(), prefix) == 0 &&
            slash != std::string::npos && slash > prefix.size(), "Unavailable");
    const auto source = number(std::string_view(proof->text).substr(prefix.size(), slash - prefix.size()));
    const auto historical = store.read_block(document, condition, source);
    require(source < doc.revision && historical && historical->parent_id == decision &&
            proof->text == "reviewer " + locator(source, *historical), "Unavailable");
    const auto& now = find(doc, condition);
    return now.revision == historical->revision && now.text == historical->text ? "Verified" : "Historical";
}

std::string render(const Store& store, const Document& doc, const std::string& command,
                   const std::string& argument) {
    if(command == "markdown") {
        const auto md = store.materialize_markdown(document, doc.revision);
        require(md.has_value(), "Unavailable");
        return *md;
    }
    const bool card = command == "card" || command == "limited";
    const bool html = command == "html";
    const auto root = card ? std::optional<Id>{decision} :
                      command == "list" ? std::optional<Id>{identifier(argument)} : std::nullopt;
    am::CanonicalSubtreeRequest request{root, max_blocks, max_blocks * max_text, true};
    if(command == "limited") request.max_blocks = 1;
    const auto result = store.read_subtree(document, doc.revision, request);
    require(result.status != am::CanonicalNavigationStatus::BudgetExceeded && !result.truncated, "BudgetExceeded");
    require(result.status == am::CanonicalNavigationStatus::Ok, "NotFound");
    std::string out;
    if(card) out += "condition-check=" + checked_condition(store, doc) + "\n";
    for(const auto& block : result.blocks) {
        if(command == "search" && block.text.find(argument) == std::string::npos) continue;
        const auto ref = locator(doc.revision, block);
        // IDs in this host profile have a restricted, attribute-safe alphabet.
        if(html) {
            out += "<p data-ref=\"" + ref + "\">" + escaped(block.text) + "</p>\n";
        } else {
            out += ref + " parent=" + (block.parent_id ? block.parent_id->value() : "-") +
                   " " + block.text + "\n";
        }
    }
    return out.empty() ? "NoMatches\n" : out;
}

std::string edit_field(Store& store, Revision at, const Id& id, const std::string& value) {
    // The host has already allowed an editor to access this whole document.
    am::AllowAllManagedMemoryAccessPolicy policy;
    am::ManagedMemoryFacade memory(store, store, policy, "editor");
    const am::ManagedMemoryKey key{"project", id.value()}, preview{"review", id.value()};
    require(memory.bind(key, document, id, at).succeeded() &&
            memory.bind(preview, document, id, at).succeeded(), "NotFound");
    const auto old = memory.read(preview);
    require(old.block && old.reference, "Unavailable");
    const auto result = memory.replace(key, at, checked(value));
    require(result.status != am::ManagedMemoryStatus::Conflict, "Conflict");
    require(result.succeeded() && result.reference && result.block, "Unavailable");
    const auto unchanged = memory.read(preview);
    require(unchanged.reference && unchanged.reference->document_revision == at && unchanged.block &&
            unchanged.block->text == old.block->text, "Unavailable");
    const auto status = result.status == am::ManagedMemoryStatus::Applied ? "Applied " : "NoChange ";
    return status + locator(result.reference->document_revision, *result.block) +
           " pinned=" + locator(at, *unchanged.block) + "\n";
}

bool list_root(const Id& id) {
    return id == Id{"backlog"} || id == Id{"done"};
}

bool task(const am::ContentBlock& item) {
    return item.kind == Kind::Heading && item.parent_id && list_root(*item.parent_id);
}

std::string change(Store& store, const Document& doc, const std::string& command,
                   const std::vector<std::string>& args) {
    am::CanonicalEditRequest request{document, doc.revision, {}};
    auto& changes = request.operations;
    if(command == "review") {
        require(args.empty());
        const auto text = "reviewer " + locator(doc.revision, find(doc, condition));
        if(store.read_block(document, mark, doc.revision)) {
            changes.emplace_back(am::ReplaceBlockText{mark, text});
        } else {
            changes.emplace_back(am::InsertBlock{{mark, 1, Kind::Paragraph, decision, text}, 0});
        }
    } else if(command == "amend") {
        require(args.size() == 2);
        changes.emplace_back(am::ReplaceBlockText{condition, checked(args[0])});
        changes.emplace_back(am::ReplaceBlockText{Id{"reason"}, checked(args[1])});
    } else if(command == "insert") {
        require(args.size() == 3);
        const auto id = identifier(args[0]), parent = identifier(args[1]);
        const bool new_task = parent == Id{"backlog"};
        require(id != mark && (new_task || task(find(doc, parent))));
        require(doc.blocks.size() < max_blocks - (store.read_block(document, mark, doc.revision) ? 0 : 1),
                "BudgetExceeded");
        const auto kind = new_task ? Kind::Heading : Kind::Paragraph;
        changes.emplace_back(am::InsertBlock{{id, 1, kind, parent, checked(args[2])}, 0});
    } else {
        require(!args.empty());
        const auto id = identifier(args[0]);
        const auto& item = find(doc, id);
        if(command == "set") {
            require(args.size() == 2 && item.kind == Kind::Paragraph && id != mark);
            return edit_field(store, doc.revision, id, args[1]);
        }
        if(command == "move") {
            require(args.size() == 2 && task(item));
            const auto parent = identifier(args[1]);
            require(list_root(parent));
            changes.emplace_back(am::MoveBlock{id, parent, 0});
        } else {
            require(command == "delete" && args.size() == 1 && item.kind == Kind::Paragraph &&
                    item.parent_id && task(find(doc, *item.parent_id)));
            changes.emplace_back(am::DeleteBlock{id});
        }
    }
    const auto result = store.commit(request);
    require(result.status != am::CanonicalEditStatus::Conflict, "Conflict");
    require(result.succeeded() && result.revision, "InvalidEdit");
    const auto status = result.status == am::CanonicalEditStatus::Ok ? "Applied@" : "NoChange@";
    return status + std::to_string(result.revision->revision) + "\n";
}

std::string run(const std::vector<std::string>& argv) {
    const auto argc = argv.size();
    require(argc >= 4);
    const std::string path = argv[1], actor = argv[2], command = argv[3];
    const bool reading = command == "card" || command == "limited" || command == "list" ||
                         command == "search" || command == "markdown" || command == "html";
    const bool editing = command == "import" || command == "set" || command == "amend" ||
                         command == "insert" || command == "delete" || command == "move";
    require((reading && (actor == "reader" || actor == "editor" || actor == "reviewer")) ||
            (actor == "reviewer" && command == "review") || (actor == "editor" && editing), "Denied");

    am::MdbxCanonicalContentStoreOptions options;
    options.path = path;
    options.table_prefix = "documents";
    if(command == "import") {
        require(argc == 5);
        auto initial = parse(argv[4]);
        require(!std::filesystem::exists(std::filesystem::u8path(path)), "Conflict");
        Store store(options);
        require(store.create_document(std::move(initial)), "Conflict");
        return "Created@0\n";
    }
    require(argc >= 5);
    require(std::filesystem::is_regular_file(std::filesystem::u8path(path)), "Unavailable");
    Store store(options);
    if(reading) {
        const bool argument = command == "list" || command == "search";
        require(argc == (argument ? 6 : 5));
        const auto doc = std::string_view(argv[4]) == "current" ?
            store.read_current(document) : store.read_revision(document, number(argv[4]));
        require(doc.has_value(), "NotFound");
        return render(store, *doc, command, argument ? checked(argv[5]) : "");
    }
    const auto doc = store.read_revision(document, number(argv[4]));
    require(doc.has_value(), "NotFound");
    return change(store, *doc, command, {argv.begin() + 5, argv.end()});
}
} // namespace

#ifdef _WIN32
int wmain(int argc, wchar_t** wide) try {
    std::vector<std::string> argv;
    for(int i = 0; i < argc; ++i) {
        argv.push_back(mdbxc::wide_to_utf8(wide[i]));
    }
#else
int main(int argc, char** args) try {
    const std::vector<std::string> argv(args, args + argc);
#endif
    std::cout << run(argv);
    return 0;
} catch(const Refusal& failure) {
    std::cout << failure.status << '\n';
    return 0;
} catch(const std::exception& error) {
    std::cerr << "documents: " << error.what() << '\n';
    return 2;
}
