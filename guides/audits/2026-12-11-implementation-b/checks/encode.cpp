// GNU ld wrap counts actual calls into the separately compiled AMXR encoder.
#include <agent_memory/domain/conversation_codec.hpp>
#include <iostream>
#include <stdexcept>
namespace am=agent_memory;
std::size_t calls=0, encoded=0;
extern "C" am::ByteBuffer __real__ZN12agent_memory35serialize_external_object_ref_bytesERKNS_17ExternalObjectRefE(const am::ExternalObjectRef&);
extern "C" am::ByteBuffer __wrap__ZN12agent_memory35serialize_external_object_ref_bytesERKNS_17ExternalObjectRefE(const am::ExternalObjectRef& v) {
    auto result=__real__ZN12agent_memory35serialize_external_object_ref_bytesERKNS_17ExternalObjectRefE(v);
    ++calls;
    encoded+=result.size();
    return result;
}
int main() {
    am::ConversationEntry e;
    e.ref={{"a",am::ConversationId{std::uint64_t{1}}},am::EntryId{std::uint64_t{2}},am::EventRevision{std::uint64_t{3}}};
    e.scope=am::ScopeId{"s"};
    e.payload=am::ConversationMessageCreated{{std::string{"external"}, {}}};
    for(int count=0;count<=2;++count) {
        if(count) {
            am::ConversationSourceBinding b;
            b.identity=count==1 ? am::ConversationSourceIdentity::ObjectRevision : am::ConversationSourceIdentity::ExternalEvent;
            b.revision=am::SourceRevisionId{"r"};
            b.adapter_recipe="v";
            b.evidence={am::ArtifactBindingId{"b"},"l"};
            b.object=am::ExternalObjectRef{"p","s","d","k",am::ExternalObjectKey{std::int64_t{-1}},am::ExternalObjectKey{std::uint64_t{42}}};
            if(count==1) b.provider_revision_marker="m";
            else b.event=am::ExternalObjectRef{"p","s","d","e",am::ExternalObjectKey{std::int64_t{-2}},am::ExternalObjectKey{std::uint64_t{13}}};
            e.source=b;
        }
        calls=encoded=0;
        const auto bytes=am::serialize_conversation_entry(e);
        std::cout<<"refs="<<count<<" calls="<<calls<<" encoded="<<encoded<<" AMCE="<<bytes.size()<<'\n';
        auto result=am::deserialize_conversation_entry({bytes.data(),bytes.size()});
        if(am::serialize_conversation_entry(result)!=bytes) throw std::runtime_error("round trip");
    }
}
