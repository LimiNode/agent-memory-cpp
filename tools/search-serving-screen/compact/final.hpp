#pragma once
#ifndef AGENT_MEMORY_HEADER_TOOLS_SEARCH_SERVING_SCREEN_COMPACT_FINAL_HPP_INCLUDED
#define AGENT_MEMORY_HEADER_TOOLS_SEARCH_SERVING_SCREEN_COMPACT_FINAL_HPP_INCLUDED

#include "../screen.hpp"
#include <agent_memory/domain/Sha256.hpp>
#include <agent_memory/index/PackedLsq32ScorerInternal.hpp>
#include <agent_memory/index/PackedTq1Pq8ScorerInternal.hpp>
#include <agent_memory/index/Thq4IntervalAdcInternal.hpp>
#include <memory>

namespace screen::compact {
using Adc = agent_memory::detail::Thq4IntervalAdc;
using Byte = std::uint8_t;
using Ids = std::vector<Id>;
using Hits = std::vector<Hit>;
enum class Kind { Fp, Half, Int8, Tq, Pq, Lsq, Split4, Split6, Rslm, TqIp, Adc };
struct Shape {
    Kind kind;
    const char* name;
    Id width;
    bool residual;
};
inline constexpr std::array<Shape,11> shapes{{
    {Kind::Fp,"fp",1536,false}, {Kind::Half,"half",768,false}, {Kind::Int8,"int8",388,false},
    {Kind::Tq,"tq",60,true}, {Kind::Pq,"pq",64,true}, {Kind::Lsq,"lsq32",36,true},
    {Kind::Split4,"plsq4",36,true}, {Kind::Split6,"plsq6",52,true}, {Kind::Rslm,"rslm1",52,true},
    {Kind::TqIp,"tqip",52,true}, {Kind::Adc,"adc",96,false}
}};
inline Shape shape(std::string_view name) {
    for (auto s : shapes) if (s.name == name) return s;
    throw std::runtime_error("unknown compact scorer");
}

template<class T>
T number(const Byte* src) {
    T value;
    std::memcpy(&value,src,sizeof(value));
    return value;
}

inline std::string_view str(const Byte* data, std::size_t n) {
    return {reinterpret_cast<const char*>(data),n};
}

using namespace agent_memory::detail;
struct Model {
    const Shape fmt;
    Vector centers, books;
    std::optional<PackedLsq32Model> lsq;
    std::optional<PackedTq1Pq8Model> pq;
    Model(const fs::path&, Shape);
    std::size_t model_bytes() const;
};

struct Prepared {
    const Model& model;
    const Vector& q;
    float inv;
    double norm;
    std::array<float,dim> rot{};
    std::optional<PackedTq1Pq8Query> pq;
    std::optional<PackedLsq32Query> lsq;
    std::vector<double> base, extra;
    Prepared(const Model&, const Vector&);
    double score(const Byte* row, const Byte* ordinal = nullptr) const;
    std::size_t table_bytes() const;
};

float fp_score(const Byte* row, const float* query, bool half);
void fp_batch(const Byte* row, Id n, const float* query, bool half, float* scores);
void pack_half(const float* row, Byte* dest);
void half_tests();
struct Filter {
    Adc engine;
    Adc::Digest transform, profile;
    explicit Filter(const fs::path& root);
    Adc::RoutedPrepared prepare(const Vector& q) const;
    std::vector<float> batch(const Adc::RoutedPrepared&, const std::vector<agent_memory::ByteView>&) const;
};
} // namespace screen::compact
#endif
