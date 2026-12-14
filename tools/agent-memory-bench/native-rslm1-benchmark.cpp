#include "Rslm1Transform.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <limits>
#include <numeric>
#include <stdexcept>
#include <string>
#include <unordered_map>
#include <vector>

namespace {
using namespace screen_rslm;
constexpr std::size_t SYMBOL_BYTES = 48, DOCUMENTS = 1000000;
struct Candidate { double score; std::int32_t id; };

template <typename T> std::vector<T> read(const std::string& path) {
  std::ifstream in(path, std::ios::binary | std::ios::ate);
  if (!in) throw std::runtime_error("cannot open " + path);
  auto end = in.tellg();
  if (end < 0 || static_cast<std::size_t>(end) % sizeof(T) != 0)
    throw std::runtime_error("unaligned input " + path);
  std::vector<T> out(static_cast<std::size_t>(end) / sizeof(T));
  in.seekg(0); in.read(reinterpret_cast<char*>(out.data()), end);
  if (!in) throw std::runtime_error("cannot read " + path);
  return out;
}

bool order(const Candidate&a,const Candidate&b){return a.score>b.score||(a.score==b.score&&a.id<b.id);}
std::vector<std::int32_t> top10(std::vector<Candidate> v){std::sort(v.begin(),v.end(),order);std::vector<std::int32_t> out;for(std::size_t i=0;i<std::min<std::size_t>(10,v.size());++i)out.push_back(v[i].id);return out;}

double nearest_percentile(std::vector<double> values, double fraction) { std::sort(values.begin(), values.end()); const auto rank=std::max<std::size_t>(1,static_cast<std::size_t>(std::ceil(fraction*values.size()))); return values[std::min(values.size()-1,rank-1)]; }

int run_full_flat(int argc, char** argv) {
  if (argc != 12) throw std::runtime_error("usage: --full-flat symbols inner outer final_norm thq centroids queries warmups repeats raw");
  auto symbols=read<std::uint8_t>(argv[2]); auto inner=read<std::uint16_t>(argv[3]); auto outer=read<std::uint16_t>(argv[4]); auto final_norm=read<float>(argv[5]); auto thq=read<std::uint8_t>(argv[6]); auto cent=read<float>(argv[7]); auto queries=read<float>(argv[8]); const auto warmups=static_cast<std::size_t>(std::stoul(argv[9])); const auto repeats=static_cast<std::size_t>(std::stoul(argv[10]));
  std::ofstream raw(argv[11]);
  if (symbols.size()!=DOCUMENTS*SYMBOL_BYTES || inner.size()!=DOCUMENTS || outer.size()!=DOCUMENTS || final_norm.size()!=DOCUMENTS || thq.size()!=DOCUMENTS*THQ_BYTES || cent.size()!=D*4 || queries.size()<152*D || !raw || warmups==0 || repeats==0) throw std::runtime_error("RSLM full-flat fixture shape differs");
  std::vector<double> timings; timings.reserve(152*repeats);
  for(std::size_t qi=0;qi<152;++qi){ const float* query=queries.data()+qi*D; std::array<float,D> qarray{}; std::copy(query,query+D,qarray.begin()); const auto qrot=rotate_forward(qarray); const double qnorm=std::sqrt(std::inner_product(query,query+D,query,0.0));
    std::array<double,THQ_BYTES*256> base_lut{}; for(std::size_t byte=0;byte<THQ_BYTES;++byte) for(std::size_t packed=0;packed<256;++packed) for(std::size_t lane=0;lane<4;++lane) base_lut[byte*256+packed]+=static_cast<double>(cent[(byte*4+lane)*4+((packed>>(lane*2))&3U)])*query[byte*4+lane];
    std::array<double, D/4*16> residual_lut{}; for(std::size_t group=0;group<D/4;++group) for(std::size_t symbol=0;symbol<16;++symbol) for(std::size_t lane=0;lane<4;++lane) residual_lut[group*16+symbol]+=static_cast<double>(C4[symbol*4+lane])*qrot[group*4+lane];
    for(std::size_t rep=0;rep<warmups+repeats;++rep){ const auto start=std::chrono::steady_clock::now(); std::array<Candidate,10> top{}; std::size_t count=0;
      for(std::size_t row=0;row<DOCUMENTS;++row){ double numerator=0.0; const auto* thq_row=thq.data()+row*THQ_BYTES; const auto* symbol_row=symbols.data()+row*SYMBOL_BYTES; for(std::size_t byte=0;byte<THQ_BYTES;++byte) numerator+=base_lut[byte*256+thq_row[byte]]; double residual_score=0.0; for(std::size_t group=0;group<D/4;++group){const auto packed=symbol_row[group/2]; const auto symbol=(group&1U)?(packed&15U):(packed>>4U); residual_score+=residual_lut[group*16+symbol];} numerator+=residual_score*ue7m9(inner[row]); const Candidate candidate{numerator/(std::max(static_cast<double>(final_norm[row])*qnorm,1e-30)),static_cast<std::int32_t>(row)}; if(count<top.size()) top[count++]=candidate; else {std::size_t worst=0; for(std::size_t i=1;i<top.size();++i) if(order(top[worst],top[i])) worst=i; if(order(candidate,top[worst])) top[worst]=candidate;} }
      std::sort(top.begin(),top.end(),order); if(rep>=warmups){const double elapsed=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-start).count(); timings.push_back(elapsed); raw<<"{\"query\":"<<qi<<",\"repeat\":"<<(rep-warmups)<<",\"timing_ms\":"<<elapsed<<",\"top10_ids\":["; for(std::size_t i=0;i<top.size();++i){if(i)raw<<',';raw<<top[i].id;} raw<<"]}\n";}
    }
  }
  std::cout<<std::fixed<<std::setprecision(6)<<"{\"status\":\"EXECUTED\",\"codec\":\"RSLM1\",\"metric\":\"reconstructed_cosine\",\"mode\":\"full_flat_1m\",\"queries\":152,\"repeats\":"<<repeats<<",\"p50_ms\":"<<nearest_percentile(timings,.5)<<",\"p95_ms\":"<<nearest_percentile(timings,.95)<<",\"p99_ms\":"<<nearest_percentile(timings,.99)<<"}\n"; return 0;
}

int run_matched(int argc, char** argv) {
  if (argc != 13 && argc != 15) throw std::runtime_error("usage: --matched symbols inner outer ids thq centroids thresholds candidate_flat offsets queries raw [warmups repeats]");
  auto symbols=read<std::uint8_t>(argv[2]); auto inner=read<std::uint16_t>(argv[3]); auto outer=read<std::uint16_t>(argv[4]); auto ids=read<std::int32_t>(argv[5]); auto thq=read<std::uint8_t>(argv[6]); auto cent=read<float>(argv[7]); auto thresholds=read<float>(argv[8]); auto candidate=read<std::uint8_t>(argv[9]); auto offsets=read<std::uint64_t>(argv[10]); auto queries=read<float>(argv[11]);
  const auto record_bytes = offsets.size() == 153 && offsets.back() != 0 && candidate.size() % offsets.back() == 0 ? candidate.size() / offsets.back() : 0;
  if(ids.empty()||symbols.size()!=ids.size()*SYMBOL_BYTES||inner.size()!=ids.size()||outer.size()!=ids.size()||cent.size()!=D*4||thq.size()!=DOCUMENTS*THQ_BYTES||thresholds.size()!=D*3||queries.size()!=152*D||offsets.size()!=153||(record_bytes!=100&&record_bytes!=148)) throw std::runtime_error("matched RSLM fixture shape differs");
  if(!std::is_sorted(ids.begin(),ids.end())||std::adjacent_find(ids.begin(),ids.end())!=ids.end()) throw std::runtime_error("RSLM1 payload IDs are not strictly sorted");
  // Materialize the immutable ID-to-payload-row map before the timed loop.
  // Candidate pages may share documents, so the payload is deduplicated rather
  // than laid out as query_count * BLOCK rows.
  std::unordered_map<std::int32_t, std::size_t> row_by_id;
  row_by_id.reserve(ids.size());
  for (std::size_t row = 0; row < ids.size(); ++row)
    row_by_id.emplace(ids[row], row);
  std::vector<std::size_t> rows(0); std::vector<double> timings;
  std::ofstream raw(argv[12]);
  if(!raw) throw std::runtime_error("cannot open matched RSLM raw output");
  const std::size_t warmups = argc == 15 ? static_cast<std::size_t>(std::stoul(argv[13])) : 0;
  const std::size_t repeats = argc == 15 ? static_cast<std::size_t>(std::stoul(argv[14])) : 1;
  if (repeats == 0) throw std::runtime_error("RSLM repeats must be positive");
  std::size_t query_parity=0;
  for(std::size_t qi=0;qi<152;++qi){
    for (std::size_t repeat = 0; repeat < warmups + repeats; ++repeat) {
    const auto start=std::chrono::steady_clock::now();
    const float* query=queries.data()+qi*D; std::array<float,D> qarray{}; std::copy(query,query+D,qarray.begin()); const auto qrot=rotate_forward(qarray); const double qnorm=std::sqrt(std::inner_product(query,query+D,query,0.0));
    std::array<float,D*4> coord{}; for(std::size_t d=0;d<D;++d) for(std::size_t l=0;l<4;++l){const float lo=l==0?-std::numeric_limits<float>::infinity():thresholds[d*3+l-1]; const float hi=l==3?std::numeric_limits<float>::infinity():thresholds[d*3+l]; const float v=query[d]; const float delta=v<lo?lo-v:(v>hi?v-hi:0.0f); coord[d*4+l]=delta*delta;}
    const auto begin=static_cast<std::size_t>(offsets[qi]), end=static_cast<std::size_t>(offsets[qi+1]); std::vector<Candidate> coarse; coarse.reserve(end-begin);
    for(std::size_t p=begin;p<end;++p){std::int32_t id=0; std::memcpy(&id,candidate.data()+p*record_bytes,4); const auto* row=thq.data()+static_cast<std::size_t>(id)*THQ_BYTES; double score=0.0; for(std::size_t b=0;b<THQ_BYTES;++b){const auto packed=row[b]; for(std::size_t lane=0;lane<4;++lane) score+=coord[(b*4+lane)*4+((packed>>(lane*2))&3U)];} coarse.push_back({score,id});}
    if(coarse.size()<BLOCK) throw std::runtime_error("matched RSLM candidate page is narrower than top128");
    std::partial_sort(coarse.begin(),coarse.begin()+BLOCK,coarse.end(),[](const Candidate&a,const Candidate&b){return a.score<b.score||(a.score==b.score&&a.id<b.id);});
    std::vector<Candidate> scored; scored.reserve(BLOCK);
    for(std::size_t i=0;i<BLOCK;++i){const auto id=coarse[i].id; auto it=row_by_id.find(id); if(it==row_by_id.end()) throw std::runtime_error("matched RSLM top128 ID missing from payload"); const auto row=it->second; scored.push_back({direct_score(symbols.data()+row*SYMBOL_BYTES,inner[row],thq.data()+static_cast<std::size_t>(id)*THQ_BYTES,cent.data(),query,qrot,qnorm),id});}
    const auto elapsed=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-start).count(); const auto top=top10(std::move(scored));
    if (repeat >= warmups) {
      timings.push_back(elapsed);
      raw<<"{\"repeat\":"<<(repeat-warmups)<<",\"query\":"<<qi<<",\"timing_ms\":"<<std::setprecision(12)<<elapsed<<",\"top10_ids\":["; for(std::size_t i=0;i<top.size();++i){if(i)raw<<',';raw<<top[i];} raw<<"]}\n";
    }
    }
  }
  std::sort(timings.begin(),timings.end()); const auto pct=[&](double p){return timings[std::min(timings.size()-1,static_cast<std::size_t>(p*timings.size()))];};
  std::cout<<std::fixed<<std::setprecision(6)<<"{\"status\":\"EXECUTED\",\"scope\":\"R4 candidate stream -> THQ top128 -> RSLM1 packed scorer\",\"queries\":152,\"warmups\":"<<warmups<<",\"repeats\":"<<repeats<<",\"p50_ms\":"<<pct(.50)<<",\"p95_ms\":"<<pct(.95)<<",\"p99_ms\":"<<pct(.99)<<"}\n"; return 0;
}

void self_test(){
  std::array<std::uint8_t,SYMBOL_BYTES> symbols{}; for(std::size_t i=0;i<SYMBOL_BYTES;++i) symbols[i]=static_cast<std::uint8_t>(((i%16)<<4)|((i+1)%16));
  const auto residual=decode_residual(symbols.data(),0x5000); for(float v:residual)if(!std::isfinite(v))throw std::runtime_error("non-finite self-test");
  constexpr std::array<std::size_t,8> checks{0,1,2,63,127,128,255,383};
  constexpr std::array<float,8> expected{-2.046750609e-7F,3.417328855e-7F,1.956614853e-7F,-8.141464747e-8F,-3.387781078e-8F,-1.184007630e-7F,1.754771973e-8F,1.870040478e-8F};
  for(std::size_t i=0;i<checks.size();++i)if(std::abs(residual[checks[i]]-expected[i])>1e-12F)throw std::runtime_error("RSLM faithful golden residual differs");
  std::array<float,D> input{}; for(std::size_t i=0;i<D;++i) input[i]=static_cast<float>(i%17)-8.0F;
  const auto rotated=rotate_forward(input); std::array<float,D> roundtrip=rotated;
  for(std::size_t block=0;block<3;++block)fwht(roundtrip.data()+block*BLOCK);
  for(std::size_t i=0;i<D;++i)roundtrip[i]*=FLIPS[(i+127)%256];
  std::array<float,D> un{}; for(std::size_t block=0;block<3;++block)for(std::size_t i=0;i<BLOCK;++i)un[block*BLOCK+PERM[i]]=roundtrip[i*3+block];
  for(std::size_t block=0;block<3;++block)fwht(un.data()+block*BLOCK); for(std::size_t i=0;i<D;++i)un[i]*=FLIPS[i%256];
  float max_error=0.0F; for(std::size_t i=0;i<D;++i)max_error=std::max(max_error,std::abs(un[i]-input[i]));
  if(max_error>1e-4F || std::abs(ue7m9(0x5000)-1.1920928955078125e-7F)>1e-12F)throw std::runtime_error("RSLM golden transform self-test failed");
  std::cout<<"native-rslm1-benchmark self-test PASS\n";
}
}

int main(int argc,char**argv){
 try {
  if(argc==2&&std::string(argv[1])=="--self-test"){self_test();return 0;}
  if(argc>=2&&std::string(argv[1])=="--matched") return run_matched(argc,argv);
  if(argc>=2&&std::string(argv[1])=="--full-flat") return run_full_flat(argc,argv);
  if(argc!=11||std::string(argv[1])!="--candidate-gate") throw std::runtime_error("usage: --candidate-gate symbols inner outer ids thq_codes centroids candidate_ids offsets queries");
  auto symbols=read<std::uint8_t>(argv[2]); auto inner=read<std::uint16_t>(argv[3]); auto outer=read<std::uint16_t>(argv[4]); auto ids=read<std::int32_t>(argv[5]); auto thq=read<std::uint8_t>(argv[6]); auto cent=read<float>(argv[7]); auto candidate=read<std::int32_t>(argv[8]); auto offsets=read<std::uint64_t>(argv[9]); auto queries=read<float>(argv[10]);
  if(ids.empty()||symbols.size()!=ids.size()*SYMBOL_BYTES||inner.size()!=ids.size()||outer.size()!=ids.size()||cent.size()!=D*4||thq.size()!=DOCUMENTS*THQ_BYTES||queries.size()!=152*D||offsets.size()!=153||candidate.size()!=offsets.back()) throw std::runtime_error("RSLM1 input shape differs: ids="+std::to_string(ids.size())+" symbols="+std::to_string(symbols.size())+" inner="+std::to_string(inner.size())+" outer="+std::to_string(outer.size())+" cent="+std::to_string(cent.size())+" thq="+std::to_string(thq.size())+" queries="+std::to_string(queries.size())+" offsets="+std::to_string(offsets.size())+" candidate="+std::to_string(candidate.size())+" last="+std::to_string(offsets.back()));
  if(!std::is_sorted(ids.begin(),ids.end())||std::adjacent_find(ids.begin(),ids.end())!=ids.end()) throw std::runtime_error("RSLM1 payload IDs are not strictly sorted");
  std::vector<std::size_t> candidate_rows(candidate.size());
  for(std::size_t p=0;p<candidate.size();++p){auto it=std::lower_bound(ids.begin(),ids.end(),candidate[p]);if(it==ids.end()||*it!=candidate[p])throw std::runtime_error("candidate ID missing from RSLM payload");candidate_rows[p]=static_cast<std::size_t>(it-ids.begin());}
  for(std::size_t qi=0;qi<152;++qi){
    const auto begin=offsets[qi], end=offsets[qi+1]; if(end<begin||end>candidate.size()) throw std::runtime_error("invalid candidate offsets");
    std::vector<Candidate> scored; scored.reserve(static_cast<std::size_t>(end-begin));
    const float* query=queries.data()+qi*D; std::array<float,D> query_array{}; std::copy(query,query+D,query_array.begin()); const auto query_rot=rotate_forward(query_array); const double query_norm=std::sqrt(std::inner_product(query,query+D,query,0.0));
    const auto start=std::chrono::steady_clock::now();
    for(std::uint64_t p=begin;p<end;++p){
      const auto position=static_cast<std::size_t>(p); const auto id=candidate[position]; const auto row=candidate_rows[position];
      const auto* code=thq.data()+static_cast<std::size_t>(id)*THQ_BYTES;
      scored.push_back({direct_score(symbols.data()+row*SYMBOL_BYTES,inner[row],code,cent.data(),query,query_rot,query_norm),id});
    }
    const auto elapsed=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-start).count(); auto top=top10(std::move(scored));
    std::cout<<"{\"query\":"<<qi<<",\"candidate_count\":"<<(end-begin)<<",\"top10_ids\":[";for(std::size_t i=0;i<top.size();++i){if(i)std::cout<<',';std::cout<<top[i];}std::cout<<"],\"timing_ms\":{\"codec_rerank\":"<<std::setprecision(10)<<elapsed<<"}}\n";
  }
 } catch(const std::exception&e){std::cerr<<"native-rslm1-benchmark: "<<e.what()<<"\n";return 2;}
}
