#include "final.hpp"

#include <Rslm1Transform.hpp>
#include <Tq1Transform.hpp>
#include <immintrin.h>

namespace screen::compact {
namespace {
template<bool Half>
inline __m256 block(const Byte* src) {
    if constexpr (Half) {
        return _mm256_cvtph_ps(_mm_loadu_si128(reinterpret_cast<const __m128i*>(src)));
    } else {
        __m256 value;
        std::memcpy(&value,src,sizeof(value));
        return value;
    }
}

// Interleave independent documents. Do not reassociate an individual
// dot product; use the existing GNU AVX2 lane and horizontal order.
template<bool Half, unsigned Rows>
void dots(const Byte* row, const float* query, float* scores) {
    constexpr auto bytes = Half ? 2 : 4;
    __m256 sums[Rows]{};
    for (std::size_t d = 0; d < dim; d += 8) {
        const auto q = _mm256_loadu_ps(query+d);
        for (auto j = 0U; j < Rows; ++j) {
            const auto v = block<Half>(row+(j*dim+d)*bytes);
            sums[j] = _mm256_add_ps(sums[j],_mm256_mul_ps(v,q));
        }
    }
    for (auto j = 0U; j < Rows; ++j) {
        alignas(32) float lanes[8];
        _mm256_store_ps(lanes,sums[j]);
        float total = 0;
        for (float x : lanes) total += x;
        scores[j] = total;
    }
}

double lookup(const std::vector<double>& table, const Byte* p, std::size_t n) {
    double sum = 0;
    for (std::size_t i = 0; i < n; ++i) sum += table[256*i+p[i]];
    return sum;
}

double dot(const float* x, const float* y, std::size_t n) {
    double s = 0;
    for (std::size_t i = 0; i < n; ++i) s += static_cast<double>(x[i])*y[i];
    return s;
}
} // namespace

void pack_half(const float* row, Byte* dest) {
    const auto exponent = _mm_set1_epi16(0x7c00);
    for (std::size_t d = 0; d < dim; d += 8) {
        const auto v = _mm256_cvtps_ph(_mm256_loadu_ps(row+d),_MM_FROUND_TO_NEAREST_INT);
        const auto invalid = _mm_cmpeq_epi16(_mm_and_si128(v,exponent),exponent);
        require(!_mm_movemask_epi8(invalid),"nonfinite binary16 result");
        std::memcpy(dest+d*2,&v,16);
    }
}

float fp_score(const Byte* row, const float* query, bool half) {
    float out;
    if (half) dots<true,1>(row,query,&out);
    else dots<false,1>(row,query,&out);
    return out;
}

void fp_batch(const Byte* row, Id n, const float* query, bool half, float* scores) {
    const auto width = half ? dim*2 : fp_bytes;
    Id j = 0;
    for (; j+4 <= n; j += 4) {
        if (half) dots<true,4>(row+j*width,query,scores+j);
        else dots<false,4>(row+j*width,query,scores+j);
    }
    for (; j < n; ++j) scores[j] = fp_score(row+j*width,query,half);
}

void half_tests() {
    // All finite IEEE binary16 bit patterns, including signed zeros and subnormals.
    Vector rows(7*dim);
    Bytes half(7*dim*2);
    for (unsigned first = 0; first < 65536; first += dim) {
        for (std::size_t j = 0; j < dim; ++j) {
            unsigned bits = (first+j)&65535;
            int exponent = (bits>>10)&31;
            rows[j] = exponent == 31 ? 0.0f : std::ldexp(float((bits&1023)+(exponent ? 1024 : 0)),
                                                       (exponent ? exponent : 1)-25);
            if (bits&32768) rows[j] = -rows[j];
        }
        pack_half(rows.data(), half.data());
        for (std::size_t j = 0; j < dim; j += 8) {
            std::array<float,8> decoded;
            _mm256_storeu_ps(decoded.data(), block<true>(half.data()+2*j));
            require(!std::memcmp(decoded.data(), rows.data()+j, 8*sizeof(float)),
                    "F16C decode or zero sign");
        }
        for (std::size_t j = 0; j < dim; ++j) {
            unsigned bits = (first+j)&65535;
            if ((bits&0x7c00) != 0x7c00)
                require(number<std::uint16_t>(half.data()+2*j)==bits,"F16C round trip");
        }
    }
    for (float v : {65536.0f,-65536.0f,std::numeric_limits<float>::infinity(),
                   std::numeric_limits<float>::quiet_NaN()}) {
        rows[dim-1]=v;
        bool rejected=false;
        try {
            pack_half(rows.data(),half.data());
        } catch(const std::runtime_error& e) {
            if(std::string(e.what())!="nonfinite binary16 result") throw;
            rejected=true;
        }
        require(rejected,"binary16 overflow accepted");
    }
    for (std::size_t j = 0; j < rows.size(); ++j) rows[j] = float(int(j%117)-58)/109;
    rows[0] = 1+1.0f/2048;
    rows[1] = 1+3.0f/2048;
    rows[2] = 65504;
    for (Id i = 0; i < 7; ++i) pack_half(rows.data()+i*dim,half.data()+i*dim*2);
    require(number<std::uint16_t>(half.data())==0x3c00 && number<std::uint16_t>(half.data()+2)==0x3c02 &&
            number<std::uint16_t>(half.data()+4)==0x7bff,"half tie or range");
    for (bool h : {true,false}) {
        const auto* p = h ? half.data() : reinterpret_cast<const Byte*>(rows.data());
        float scores[7];
        fp_batch(p,7,rows.data()+dim,h,scores);
        for (Id i=0; i<7; ++i)
            require(scores[i]==fp_score(p+i*(h ? 2 : 4)*dim,rows.data()+dim,h),"batch changed order");
    }
}

Model::Model(const fs::path& root, Shape s) : fmt(s) {
    if (!fmt.residual) return;
    centers = load<float>(root/"base",dim*4);
    if (s.kind == Kind::Pq) pq.emplace(std::move(centers),load<float>(root/"pq.book",8*256*48));
    if (s.kind == Kind::Lsq) {
        const auto b = load<Byte>(root/"lsq32.book",32*256*dim*4);
        lsq.emplace(std::string(str(reinterpret_cast<const Byte*>(centers.data()),6144)),
                    std::string(str(b.data(),b.size())));
        Vector().swap(centers);
    }
    if (s.kind == Kind::Split4 || s.kind == Kind::Split6)
        books = load<float>(root/(std::string(s.name)+".book"),(s.width-4)*256*48);
    for (const auto& bank : {&centers,&books})
        for (auto v : *bank) require(std::isfinite(v),"nonfinite compact model");
}

std::size_t Model::model_bytes() const {
    return pq ? 399360 : lsq ? 12589056 : (centers.size()+books.size())*4;
}

Prepared::Prepared(const Model& m, const Vector& query) : model(m), q(query) {
    require(q.size()==dim,"query dimensions");
    norm = std::sqrt(dot(q.data(),q.data(),dim));
    require(norm>0 && std::isfinite(norm),"invalid query");
    inv = 1/std::sqrt(fp_score(reinterpret_cast<const Byte*>(q.data()),q.data(),false));
    if (m.pq) pq.emplace(m.pq->prepare(q));
    if (m.lsq) lsq.emplace(m.lsq->prepare(q));
    if (!m.fmt.residual || pq || lsq) return;
    base.resize(96*256);
    for (unsigned b = 0; b<96; ++b) for (unsigned u=0; u<256; ++u) {
        for (unsigned j=0; j<4; ++j) {
            const auto d = 4*b+j;
            base[b*256+u] += double(q[d])*m.centers[d*4+((u>>(2*j))&3)];
        }
    }
    if (!m.books.empty()) {
        const auto depth = (m.fmt.width-4)/8;
        extra.resize(depth*8*256);
        for (unsigned i=0; i<extra.size(); ++i)
            extra[i] = dot(m.books.data()+i*48,q.data()+48*(i/(depth*256)),48);
    } else if (m.fmt.kind==Kind::Tq || m.fmt.kind==Kind::TqIp) {
        const auto rotated = screen_tq::rotate(q.data());
        extra.resize(48*256);
        for (unsigned b=0; b<48; ++b) for (unsigned u=0; u<256; ++u)
            for (unsigned j=0; j<8; ++j)
                extra[b*256+u] += ((u>>j)&1 ? 0.7978846 : -0.7978846)*rotated[b*8+j];
    } else {
        require(m.fmt.kind==Kind::Rslm,"missing side model");
        std::copy(q.begin(),q.end(),rot.begin());
        rot = screen_rslm::rotate_forward(rot);
    }
}

std::size_t Prepared::table_bytes() const {
    return pq ? 311296 : lsq ? 262144 : (base.size()+extra.size())*8;
}

double Prepared::score(const Byte* row, const Byte* ordinal) const {
    require(row && (!model.fmt.residual || ordinal),"missing row component");
    const auto kind = model.fmt.kind;
    if (kind==Kind::Fp || kind==Kind::Half)
        return fp_score(row,q.data(),kind==Kind::Half);
    if (kind==Kind::Int8) {
        const auto length = number<float>(row+dim);
        require(std::isfinite(length) && length>0,"invalid inverse length");
        return score_i8(reinterpret_cast<const std::int8_t*>(row),length,q.data(),false)*inv;
    }
    double v;
    if (pq) {
        pq->score_batch(model.pq->identity(),str(ordinal,96),str(row,64),&v,1,1);
        return v;
    }
    if (lsq) {
        Byte packed[132];
        std::memcpy(packed,ordinal,96);
        std::memcpy(packed+96,row,36);
        lsq->score_batch(model.lsq->identity(),str(packed,132),&v,1,1);
        return v;
    }

    require(model.fmt.residual,"ADC requires interval table");
    v = lookup(base,ordinal,96);
    if (kind==Kind::Tq || kind==Kind::TqIp) {
        const float scale = number<float>(row+48);
        require(std::isfinite(scale) && scale>=0,"TQ residual scale");
        const auto value = v+lookup(extra,row,48)*scale;
        if (kind==Kind::TqIp) return value;
        const auto length = number<double>(row+52);
        require(length>0 && std::isfinite(length),"TQ norm");
        return value/(norm*length);
    }
    if (kind==Kind::Rslm) {
        const float inner = screen_rslm::ue7m9(number<std::uint16_t>(row+48));
        const float outer = screen_rslm::ue7m9(number<std::uint16_t>(row+50));
        require(inner>=0 && outer>0,"RSLM scales");
        for (unsigned j=0; j<96; ++j) {
            unsigned symbol = (row[j/2] >> (j%2 ? 0 : 4))&15;
            for (unsigned d=0; d<4; ++d)
                v += static_cast<double>(screen_rslm::C4[symbol*4+d]*inner)*rot[4*j+d];
        }
        return v*outer;
    }
    const auto width = model.fmt.width-4;
    const auto denom = number<float>(row+width);
    require(denom>0 && std::isfinite(denom),"PLSQ norm");
    return (v+lookup(extra,row,width))/(norm*denom);
}

Filter::Filter(const fs::path& root) :
    engine(load<Adc::Thresholds>(root/"thresholds",dim)),
    transform(agent_memory::sha256("intfloat/multilingual-e5-small:614241f622f53c4eeff9890bdc4f31cfecc418b3:passage:mean:l2:screen-v1")),
    profile(engine.profile_id(transform)) {}

Adc::RoutedPrepared Filter::prepare(const Vector& q) const {
    return engine.prepare_routed_byte_lut(q,transform,Adc::routed_lut_bytes).value();
}

std::vector<float> Filter::batch(const Adc::RoutedPrepared& p,
                                 const std::vector<agent_memory::ByteView>& codes) const {
    require(codes.size()<=2048,"ADC tile size");
    return Adc::score_routed_byte_lut(p,profile,codes,codes.size()*96).value();
}

} // namespace screen::compact
