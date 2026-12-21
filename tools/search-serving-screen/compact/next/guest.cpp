// Linux test guest, PID 1 supplies read-only virtio disks. Measure the
// complete configured guest, not a process-local resident-set target.
#include "resident.hpp"
#include "step.hpp"

#include <fcntl.h>
#include <linux/fs.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <sys/resource.h>
#include <unistd.h>
#include <iostream>

namespace screen::compact::narrow {
namespace {

struct Mapping {
    int fd=-1;
    Byte* data=nullptr;
    std::size_t extent=0;
    Mapping()=default;
    Mapping(const Mapping&)=delete;
    Mapping& operator=(const Mapping&)=delete;
    std::size_t mapped=0;
    void sequential(bool on) const {
        require(mapped && madvise(data,mapped,
                                  on ? MADV_SEQUENTIAL : MADV_RANDOM)==0,"step hint");
    }
    ~Mapping() {
        if(data) munmap(data,extent);
        if(fd!=-1) close(fd);
    }
    void open(char letter,std::size_t size,bool sequential) {
        const auto device=std::string("/dev/vd")+letter;
        fd=::open(device.c_str(),O_RDONLY);
        std::uint64_t bytes{};
        int ro=0;
        require(fd>=0,"cannot open read-only volume");
        require(ioctl(fd,BLKGETSIZE64,&bytes)==0,"volume size query failed");
        require(ioctl(fd,BLKROGET,&ro)==0 && ro,"volume not read-only");
        std::cout << "VOLUME " << device << ' ' << bytes << " expected " << size << std::endl;
        require(bytes==(size+511)/512*512,"unexpected volume extent");
        constexpr std::size_t page=4096;
        require(sysconf(_SC_PAGESIZE)==page && size>=page && !data,"mapping shape");
        const auto pages=size/page*page;
        mapped=pages;
        extent=(size+page-1)/page*page;
        // This raw virtio disk rounds up to sectors. Map only full pages
        // inside our reservation; supply the exact last partial page via
        // the initramfs. Never pad/discard a final document.
        void* p=mmap(nullptr,extent,PROT_NONE,MAP_PRIVATE|MAP_ANONYMOUS,-1,0);
        require(p!=MAP_FAILED,"reservation");
        data=static_cast<Byte*>(p);
        require(mmap(p,pages,PROT_READ,MAP_FIXED|MAP_SHARED,fd,0)==p,"block mapping");
        if(size!=pages) {
            require(mprotect(data+pages,page,PROT_READ|PROT_WRITE)==0,"tail allocation");
            std::ifstream tail(std::string("/tail-")+letter,std::ios::binary);
            require(bool(tail.read(reinterpret_cast<char*>(data+pages),size-pages)) &&
                    tail.peek()==EOF && mprotect(data+pages,page,PROT_READ)==0,"missing tail");
        }
        require(madvise(data,pages,sequential ? MADV_SEQUENTIAL : MADV_RANDOM)==0,"access hint");
    }
};

// Diagnostic control for raw virtio page faults. The validated mapping
// remains the source for the unrounded last page only. No queueing or
// read cache across topics. Compare with the normal mapped path separately.
struct PageRows {
    static constexpr std::size_t page=4096, bytes=population*i8_bytes;
    alignas(page) Byte buffer[page];
    Byte split[i8_bytes];
    Mapping& src;
    std::size_t active=bytes;
    std::size_t reads=0;
    explicit PageRows(Mapping& column):src(column) {}

    const Byte* part(std::size_t offset) {
        const auto start=offset/page*page;
        if(start+page>bytes) return src.data+offset;
        if(active!=start) {
            require(active==bytes || active<start,"out-of-order page");
            require(pread(src.fd,buffer,page,static_cast<off_t>(start))==ssize_t(page),
                    "direct page read");
            active=start;
            ++reads;
        }
        return buffer+offset%page;
    }

    const Byte* row(Id id) {
        const auto offset=std::size_t(id)*i8_bytes;
        const auto left=page-offset%page;
        const auto* first=part(offset);
        if(left>=i8_bytes) return first;
        std::memcpy(split,first,left);
        std::memcpy(split+left,part(offset+left),i8_bytes-left);
        return split;
    }
};

void restore(Bank& b,char drive) {
    std::ifstream in(std::string("/dev/vd")+drive,std::ios::binary);
    auto read=[&](auto& v,std::size_t count) {
        Id n{};
        require(in.read(reinterpret_cast<char*>(&n),4) && n==count,"fixture length");
        v.resize(n);
        if(n) require(bool(in.read(reinterpret_cast<char*>(v.data()),n*sizeof(v[0]))),"short model");
    };
    auto stream=[&](Stream& s,Id cells,bool ivf) {
        read(s.offsets,cells ? cells+1 : 0);
        read(s.ids,cells ? population : 0);
        read(s.means,ivf ? cells*dim : 0);
        read(s.coarse,ivf ? 0 : (cells+31)/32*32*dim);
        read(s.scales,cells && !ivf ? dim : 0);
        if(!cells) return;
        require(s.offsets.front()==0 && s.offsets.back()==population &&
                std::is_sorted(s.offsets.begin(),s.offsets.end()) &&
                *std::max_element(s.ids.begin(),s.ids.end())<population,"invalid postings");
    };
    auto& r=b.router;
    r.population=population;
    const bool ivf=b.mode=="ivf";
    stream(r.ivf,ivf ? 2048 : 0,true);
    const Id cells[]={65108,65039,65191};
    for(Id i=0; i<3; ++i) stream(r.heads[i],ivf ? 0 : cells[i],false);
    if(b.mode=="step") {
        require(b.width==32,"scale profile");
        read(b.index,0);
        read(b.data,4*population);
        for(const auto& head:r.heads) {
            for(Id i=0;i<head.count();++i) {
                for(Id j=0;j<std::min<std::size_t>(32,head.extent(i));++j) {
                    auto id=head.ids[head.offsets[i]+j];
                    float v=number<float>(b.data.data()+4*id);
                    require(v>0 && std::isfinite(v),"missing routing scale");
                }
            }
        }
        return;
    }
    read(b.index,b.width ? population : 0);
    std::size_t unique=0;
    for(auto i:b.index) if(i!=invalid_id) require(i==unique++,"bad FF index");
    require(unique<=population && (b.mode=="q4" || unique<300000),"guest FF budget");
    read(b.data,unique*(b.mode=="q4" ? bytes4 : i8_bytes));
}

unsigned long long field(const std::string& path,const std::string& key) {
    std::ifstream input(path);
    std::string name,rest;
    unsigned long long value;
    while(input>>name>>value) {
        if(name==key) return value;
        std::getline(input,rest);
    }
    throw std::runtime_error("missing "+key);
}

Json state() {
    Json j;
    for(char c='a'; c<='c'; ++c) {
        std::ifstream in(std::string("/sys/block/vd")+c+"/stat");
        unsigned long long reads=0,merged=0,sectors=0,ms=0;
        if(in>>reads>>merged>>sectors>>ms)
            j[std::string(1,c)]={reads,sectors,ms};
    }
    for(auto key:{"MemTotal:","MemAvailable:","Cached:","Buffers:","SwapTotal:"})
        j[key]=field("/proc/meminfo",key);
    for(auto key:{"pgmajfault","pgfault","pgscan_direct","workingset_refault_file"})
        j[key]=field("/proc/vmstat",key);
    rusage r{};
    getrusage(RUSAGE_SELF,&r);
    j["peak_kib"]=r.ru_maxrss;
    j["maj"]=r.ru_majflt;
    return j;
}

int measure() {
    std::string mode;
    Id width=0,depth=0,count=0;
    std::ifstream plan("/plan");
    require(plan>>mode>>width>>depth>>count && count>0 && count<=256,"plan");
    std::string source;
    require(bool(plan>>source) && (source=="mapped" || source=="pages"),"reader");
    const bool pages=source=="pages";
    const auto queries=load<float>("/queries",256*dim);
    const bool fp=mode=="fp", direct=fp || mode=="int8", l1=mode=="l1";
    const bool lists=mode=="lists";
    const bool step=mode=="step";
    require(direct || l1 || lists || (step && !pages) || mode=="ivf" || mode=="coarse" ||
            mode=="q4" || mode=="q8","unsupported");
    require(!lists || (width>=2048 && width<=population && depth==2048),"list shape");
    require(!field("/proc/meminfo","SwapTotal:"),"swap enabled");
    Mapping final,base;
    Bank b;
    b.mode=lists ? "ivf" : mode;
    b.width=lists ? 0 : width;
    std::optional<Adc> model;
    const auto before=state();
    const auto start=Clock::now();
    final.open('a',population*(fp ? fp_bytes : i8_bytes),direct);
    if(pages) {
        const auto flags=fcntl(final.fd,F_GETFL);
        require(!direct && flags>=0 && fcntl(final.fd,F_SETFL,flags|O_DIRECT)==0,
                "unsupported direct page reads");
    }
    if(l1 || lists) {
        require(lists || (width>=10 && width<=2048),"invalid filter depth");
        base.open(lists ? 'c' : 'b',population*thq_bytes,true);
        model.emplace(load<Adc::Thresholds>("/thresholds",dim));
    }
    if(!direct && !l1) {
        restore(b,'b');
    }
    const auto load_us=elapsed(start);
    std::cout << "DATA " << Json{{"mode",mode},{"model",b.active()+(model?4608:0)},
        {"reader",source},{"before",before},{"loaded",state()},{"load_us",load_us}} << std::endl;
    for(Id i=0; i<count; ++i) {
        const Vector q(queries.begin()+i*dim,queries.begin()+(i+1)*dim);
        Ids top;
        PageRows aligned(final);
        double route_us=0;
        const auto t=Clock::now();
        if(direct) {
            top=scan(final.data,q,!fp);
        } else {
            if(l1) b.router.selected=compact_scan(base.data,q,*model,width);
            else if(lists) b.router.selected=list_scan(b,base.data,q,*model,width,depth);
            else if(step) {
                final.sequential(true);
                ordered(b,q,depth,final.data);
                final.sequential(false);
            }
            else b.run(q,depth);
            route_us=elapsed(t);
            const auto planned=l1 ? width : (lists ? depth : 5000);
            if(pages)
                top=finish_with(b.router.selected,[&aligned](Id id) { return aligned.row(id); },q,planned);
            else top=finish(b.router.selected,final.data,q,planned);
        }
        const auto total_us=elapsed(t);
        std::cout << "DATA " << Json{{"q",i},{"top",top},{"route_us",route_us},
            {"set",checksum(b.router.selected)},{"pages",aligned.reads},
            {"total_us",total_us},{"after",state()}} << std::endl;
    }
    if(pages && count<=3) {
        // Pilot only, after all query observations. One period of row
        // alignment modulo 4096 and the final incomplete page.
        PageRows test(final);
        auto verify=[&](Id id) {
            require(!std::memcmp(test.row(id),final.data+id*i8_bytes,i8_bytes),
                    "split document mismatch");
        };
        for(Id j=0;j<1024;++j) verify(j);
        for(Id j=population-16;j<population;++j) verify(j);
        std::cout << "PAGE-CHECK 1040" << std::endl;
    }
    return 0;
}
} // namespace
} // namespace screen::compact::narrow

int main() try {
    return screen::compact::narrow::measure();
} catch(const std::exception& e) {
    std::cerr << "ERROR: " << e.what() << '\n';
    return 1;
}
