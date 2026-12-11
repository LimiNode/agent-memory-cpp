// Measure only the DTO assignment used by the segmented writer, outside a transaction.
#include <agent_memory/lexical/LexicalSegmentEncoding.hpp>
#include <cstdlib>
#include <iostream>
#include <new>
#include <string>
#include <utility>
namespace {
bool measuring=false;
std::size_t calls=0, bytes=0;
}
void* operator new(std::size_t n) {
    if(measuring) { ++calls; bytes+=n; }
    if(auto* p=std::malloc(n ? n : 1)) return p;
    throw std::bad_alloc{};
}
void operator delete(void* p) noexcept { std::free(p); }
void operator delete(void* p, std::size_t) noexcept { std::free(p); }
int main() {
    using namespace agent_memory;
    for(bool move: {false,true}) {
        FlatLexicalPostingSegment segment;
        for(std::size_t i=1;i<=1024;++i) {
            FlatLexicalPosting value;
            value.unit_id=KnowledgeUnitId{static_cast<std::uint64_t>(i)};
            value.resource_id=ResourceId{std::string(128,'r')};
            value.projection_version.derivation_fingerprint=std::string(64,'f');
            segment.postings.push_back(std::move(value));
        }
        LexicalSegmentRow row;
        bytes=calls=0;
        measuring=true;
        if(move) row.segment=std::move(segment);
        else row.segment=segment;
        measuring=false;
        if(row.segment.postings.size()!=1024 || row.segment.postings.back().resource_id.value().size()!=128) return 1;
        std::cout<<(move ? "move" : "copy")<<" postings="<<row.segment.postings.size()
                 <<" sizeof_posting="<<sizeof(FlatLexicalPosting)<<" requests="<<calls<<" bytes="<<bytes<<'\n';
    }
}
