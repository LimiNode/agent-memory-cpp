#define main run_reference_suite
#include "tests/storage/conversation_store_test.cpp"
#undef main
int main() {
    if (run_reference_suite() != 0) return 1;
    am::InMemoryConversationStore store(options());
    create(store);
    append(store, message(1, "same text"));
    append(store, message(2, "same text"));
    auto n = message(1, "same text", 2);
    n.metadata.actor = am::ActorRef{"reference", am::ActorId{std::uint64_t{12}}};
    const auto first = store.correct(access(), n, ref(1).revision, "actor-fix");
    expect(first.status == am::ConversationWriteStatus::Applied, "actor correction");
    const auto old = store.read_exact(access(), ref(1));
    expect(old.records.size() == 1 &&
           old.records[0].envelope.metadata.actor->id.value() == 7, "old actor");
    const auto now = store.read_current(access(), conversation());
    expect(now.messages.size() == 2 &&
           now.messages[0].origin_metadata.actor->id.value() == 12 &&
           now.messages[1].origin_metadata.actor->id.value() == 7, "only one changed");
    const auto history = store.read_history(access(), conversation());
    expect(history.records.size() == 3 &&
           history.records[1].correction->reason_code == "actor-fix", "history");
    expect(current_text(now, 0) == "same text" &&
           current_text(now, 1) == "same text", "text");
    expect(store.correct(access(), n, ref(1).revision, "actor-fix").status ==
           am::ConversationWriteStatus::Conflict, "stale revision");
    std::cout << "PASS old=7 current=12 neighbor=7 history=3 reason=actor-fix stale=Conflict\n";
}
