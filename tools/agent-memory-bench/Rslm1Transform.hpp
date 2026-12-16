#pragma once
#ifndef AGENT_MEMORY_HEADER_TOOLS_AGENT_MEMORY_BENCH_RSLM1_TRANSFORM_HPP_INCLUDED
#define AGENT_MEMORY_HEADER_TOOLS_AGENT_MEMORY_BENCH_RSLM1_TRANSFORM_HPP_INCLUDED

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <vector>

// Shared with native-rslm1-benchmark.cpp. Keep its reduction order.
namespace screen_rslm {
constexpr std::size_t D = 384, BLOCK = 128, THQ_BYTES = 96;

constexpr std::array<float, 64> C4 = {
 -0.667223f,-1.156572f,0.867890f,0.619376f, -0.000491f,-0.000645f,-0.001313f,-0.002269f,
  1.188668f,-0.673327f,0.886783f,0.485405f, -0.467725f,0.209985f,-0.069217f,1.624921f,
 -0.229568f,-1.455663f,-0.377640f,-0.769526f, 0.511224f,-1.060941f,-0.839085f,0.904128f,
  1.366460f,-0.348822f,-0.473865f,-0.835606f, -0.532846f,0.303232f,-0.567821f,-1.482903f,
  0.698791f,1.232136f,0.409275f,-0.842221f, 0.173459f,-0.451141f,1.204719f,-1.121391f,
 -1.366599f,-0.395756f,-0.898790f,0.266300f, -0.683748f,1.503576f,-0.367668f,0.225374f,
 -1.431984f,0.286363f,0.771768f,-0.418472f, 0.013678f,0.749156f,1.416614f,0.582220f,
  0.228653f,0.377476f,-1.638933f,-0.070251f, 1.178144f,0.832109f,-0.293186f,0.860906f};
constexpr std::array<float, D> FLIPS = [] { std::array<float,D> a{}; const char* s =
    "+-----+--+----+++++--+++-++++-++-++++-++--+--+----++----+--+---++++-++++--+--++++---++++"
    "-+--++-++++-++++--+----+----++++-++-++--++++-++++-++-++-++-++--++--+--+-++++--++-++++--++"
    "++---++--+-+++-+++-+++++++---+-+--++++-++++++++-+--++--+--++++--+++++----++-+----";
    for(std::size_t i=0;i<D;++i)a[i]=(s[i%256]=='+'?1.0f:-1.0f);
    return a;
}();
constexpr std::array<std::size_t, D> PERM = {106,71,37,89,32,11,101,120,19,18,24,114,103,63,58,92,44,38,76,23,20,1,95,17,45,82,74,14,86,5,13,123,117,34,53,109,40,107,115,48,49,41,3,73,52,100,22,64,80,55,6,12,26,94,113,50,87,105,127,36,90,59,46,111,102,118,35,125,65,78,42,4,110,79,126,9,0,99,81,29,108,75,2,43,116,28,31,15,57,66,56,47,83,85,51,39,91,25,88,119,96,69,27,54,77,67,33,21,70,60,84,124,16,98,68,97,8,104,62,93,122,10,121,72,112,30,7,61};

inline float ue7m9(std::uint16_t bits) {
  if (!bits) return 0.0f;
  std::uint32_t value = (static_cast<std::uint32_t>(bits) << 14U) + 0x20000000U;
  float out; std::memcpy(&out, &value, sizeof(out)); return out;
}
inline void fwht(float* x) {
  for (std::size_t width=1;width<BLOCK;width<<=1U)
    for (std::size_t base=0;base<BLOCK;base+=2*width)
      for (std::size_t lane=0;lane<width;++lane) { float a=x[base+lane], b=x[base+width+lane]; x[base+lane]=a+b; x[base+width+lane]=a-b; }
  const float scale=1.0f/std::sqrt(128.0f); for(std::size_t i=0;i<BLOCK;++i)x[i]*=scale;
}
inline std::array<float,D> decode_residual(const std::uint8_t* symbols, std::uint16_t scale) {
  std::array<float,D> x{};
  for(std::size_t g=0;g<D/4;++g){const auto packed=symbols[g/2]; const auto sym=static_cast<std::size_t>((g&1U)?(packed&15U):(packed>>4U)); for(std::size_t lane=0;lane<4;++lane)x[g*4+lane]=C4[sym*4+lane]*ue7m9(scale);}
  for(std::size_t block=0;block<3;++block)fwht(x.data()+block*BLOCK);
  for(std::size_t i=0;i<D;++i)x[i]*=FLIPS[(i+127)%256];
  std::array<float,D> un{}; for(std::size_t block=0;block<3;++block)for(std::size_t i=0;i<BLOCK;++i)un[block*BLOCK+PERM[i]]=x[i*3+block];
  for(std::size_t block=0;block<3;++block)fwht(un.data()+block*BLOCK);
  for(std::size_t i=0;i<D;++i)un[i]*=FLIPS[i%256];
  return un;
}
inline std::array<float,D> rotate_forward(std::array<float,D> x) {
  for(std::size_t i=0;i<D;++i)x[i]*=FLIPS[i%256];
  for(std::size_t block=0;block<3;++block)fwht(x.data()+block*BLOCK);
  std::array<float,D> inter{};
  for(std::size_t block=0;block<3;++block)
    for(std::size_t i=0;i<BLOCK;++i) inter[i*3+block]=x[block*BLOCK+PERM[i]];
  for(std::size_t i=0;i<D;++i)inter[i]*=FLIPS[(i+127)%256];
  for(std::size_t block=0;block<3;++block)fwht(inter.data()+block*BLOCK);
  return inter;
}
inline double direct_score(const std::uint8_t* symbols, std::uint16_t inner,
                    const std::uint8_t* thq_row, const float* centroids,
                    const float* query, const std::array<float,D>& query_rot,
                    double query_norm) {
  std::array<float,D> base{};
  for(std::size_t byte=0;byte<THQ_BYTES;++byte) {
    const auto packed=thq_row[byte];
    for(std::size_t lane=0;lane<4;++lane) {
      const auto d=byte*4+lane; const auto level=(packed>>(lane*2U))&3U;
      base[d]=centroids[d*4+level];
    }
  }
  const auto base_rot=rotate_forward(base); const float scale=ue7m9(inner);
  // The positive outer UE7M9 scale multiplies the full reconstructed vector,
  // so it cancels from cosine ordering and is intentionally absent here.
  double dot=0.0, norm2=0.0, residual_norm2=0.0, cross=0.0;
  for(std::size_t d=0;d<D;++d) { dot += static_cast<double>(base[d])*query[d]; norm2 += static_cast<double>(base[d])*base[d]; }
  for(std::size_t g=0;g<D/4;++g) {
    const auto packed=symbols[g/2]; const auto symbol=static_cast<std::size_t>((g&1U)?(packed&15U):(packed>>4U));
    for(std::size_t lane=0;lane<4;++lane) {
      const float value=C4[symbol*4+lane]*scale; const auto d=g*4+lane;
      dot += static_cast<double>(value)*query_rot[d]; residual_norm2 += static_cast<double>(value)*value; cross += static_cast<double>(value)*base_rot[d];
    }
  }
  norm2 += residual_norm2 + 2.0*cross;
  return dot / std::sqrt(std::max(norm2, 1e-30) * std::max(query_norm*query_norm, 1e-30));
}
} // namespace screen_rslm

#endif
