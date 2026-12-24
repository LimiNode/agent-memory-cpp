#include "storage.hpp"

namespace screen {

// DE full-population flat-finalist-materialization-v2 only. The model
// stays resident; the complete row payload is loaded only during import.
void Store::read_lsq(const std::string& path, bool build) {
    constexpr std::size_t book_bytes = 32*256*dim*4;
    constexpr std::size_t start = 4000020, books = start+32000000;
    constexpr std::size_t centers = books+book_bytes, norms = centers+6144;
    require(fs::file_size(path) == norms+4000000 && n <= 1000000, "LSQ shape");
    std::ifstream in(path, std::ios::binary);
    auto slice = [&](std::size_t offset, std::size_t size) {
        in.seekg(static_cast<std::streamoff>(offset));
        std::string bytes(size, '\0');
        require(bool(in.read(bytes.data(), size)), "LSQ slice");
        return bytes;
    };
    if (build) {
        const auto all = slice(0, norms+4000000);
        const Adc::Digest digest{0x04,0xd4,0xa7,0x44,0x78,0x8e,0x57,0x89,
                                 0xad,0x4e,0x92,0xf3,0xa1,0x51,0x22,0xf8,
                                 0xb2,0xce,0x48,0xd3,0xad,0x82,0xe5,0x74,
                                 0x4e,0x8c,0x64,0xcc,0xc2,0x64,0x56,0x98};
        require(agent_memory::sha256(all) == digest, "wrong historical LSQ rows");
        side.resize(36*n);
        for (Id i = 0; i < n; ++i) {
            require(!std::memcmp(all.data()+20+4*i, &i, 4), "LSQ permutation");
            std::memcpy(side.data()+36*i, all.data()+start+32*i, 32);
            std::memcpy(side.data()+36*i+32, all.data()+norms+4*i, 4);
        }
    }
    model = std::make_unique<agent_memory::detail::PackedLsq32Model>(
        slice(centers,6144),slice(books,book_bytes));
    const auto& id = model->identity();
    expected.append(reinterpret_cast<const char*>(id.data()), id.size());
}

void Store::ingest(const Json& cfg, const fs::path& input, const Adc& adc, Json& result) {
    std::ifstream source(cfg.at("docs").get<std::string>(), std::ios::binary);
    std::ifstream expected_codes;
    if (cfg.contains("codes")) expected_codes.open(cfg.at("codes").get<std::string>(), std::ios::binary);
    // Keep an integral number of physical blocks in every import transaction.
    // The closed fixtures need at most a 256-row FP block and one of two
    // compact layouts. The final block is deliberately unpadded.
    Id group = std::lcm(block[Fp], std::lcm(block[I8],block[Thq]));
    if (model) group = std::lcm(group,block[Lsq]);
    require(group && group <= 16384, "incompatible import geometry");
    const Id chunk = 16384/group*group;
    Vector rows(chunk*dim), row(dim);
    std::array<Bytes, 4> encoded;
    std::vector<Column> columns_to_load{Fp, I8, Thq};
    if (model) columns_to_load.push_back(Lsq);
    Json columns = Json::array();
    if (!conn) {
        resident.resize(n*dim);
        for (auto col : columns_to_load) if (col != Fp) ram[col].resize(n*stride[col]);
    }
    for (auto col : columns_to_load) {
        encoded[col].resize(chunk*stride[col]);
        columns.push_back({{"stride",stride[col]}, {"block",block[col]}, {"encode_us",0.0},
                           {"write_us",0.0}, {"logical",stride[col]*n}});
    }
    Bytes canonical(chunk*thq_bytes);
    const auto t = Clock::now();
    for (Id begin = 0; begin < n; begin += chunk) {
        const auto count = std::min(n-begin, chunk);
        require(bool(source.read(reinterpret_cast<char*>(rows.data()), count*fp_bytes)), "missing FP32");
        if (cfg.contains("codes"))
            require(bool(expected_codes.read(reinterpret_cast<char*>(canonical.data()), count*thq_bytes)),
                    "missing THQ");
        for (auto col : columns_to_load) {
            auto start = Clock::now();
            if (col == Fp) {
                std::memcpy(encoded[Fp].data(), rows.data(), count*fp_bytes);
            } else if (col == Lsq) {
                for (Id i = 0; i < count; ++i) {
                    auto* bytes = encoded[Lsq].data()+i*stride[Lsq];
                    std::memcpy(bytes, encoded[Thq].data()+i*thq_bytes, thq_bytes);
                    std::memcpy(bytes+thq_bytes, side.data()+36*(begin+i), 36);
                }
            } else if (col == I8) {
                for (Id i = 0; i < count; ++i) {
                    const auto* v = rows.data()+i*dim;
                    auto* bytes = encoded[I8].data()+i*i8_bytes;
                    float peak = 0;
                    for (std::size_t d = 0; d < dim; ++d) peak = std::max(peak, std::abs(v[d]));
                    require(std::isfinite(peak) && peak > 0, "zero vector");
                    const float step = peak/127;
                    int len = 0;
                    for (std::size_t d = 0; d < dim; ++d) {
                        auto coord = static_cast<int>(std::nearbyint(v[d]/step));
                        require(coord >= -127 && coord <= 127, "invalid signed coordinate");
                        len += coord*coord;
                        bytes[d] = static_cast<std::uint8_t>(coord);
                    }
                    const float inverse = 1/std::sqrt(static_cast<float>(len));
                    std::memcpy(bytes+dim, &inverse, sizeof(inverse));
                }
            } else {
                for (Id i = 0; i < count; ++i) {
                    std::copy_n(rows.data()+i*dim, dim, row.begin());
                    auto code = adc.encode(row);
                    std::memcpy(encoded[Thq].data()+i*thq_bytes, code.data(), thq_bytes);
                }
                if (cfg.contains("codes"))
                    require(!std::memcmp(canonical.data(), encoded[Thq].data(), count*thq_bytes),
                            "THQ is not the historical row");
            }
            columns[col]["encode_us"].get_ref<double&>() += elapsed(start);
            start = Clock::now();
            if (conn) {
                auto tx = conn->transaction(TxMode::WRITABLE);
                require(chunk%block[col] == 0, "non-divisor packing");
                for (Id i = 0; i < count; i += block[col]) {
                    const auto* p = encoded[col].data()+stride[col]*i;
                    cols[col]->insert_or_assign(key((begin+i)/block[col]),
                        std::string(reinterpret_cast<const char*>(p), extent(col, begin+i)), tx);
                }
                tx.commit();
            } else if (col == Fp) {
                std::copy_n(rows.data(), count*dim, resident.data()+dim*begin);
            } else {
                std::memcpy(ram[col].data()+stride[col]*begin, encoded[col].data(), count*stride[col]);
            }
            columns[col]["write_us"].get_ref<double&>() += elapsed(start);
        }
    }
    result["columns"] = columns;
    std::string{}.swap(side);
    if (cfg.contains("lexical")) {
        std::ifstream data(input/"lexical.bin", std::ios::binary);
        auto read = [&](std::size_t multiplier) {
            Id size;
            require(bool(data.read(reinterpret_cast<char*>(&size), 4)) &&
                    size > 0 && size <= 1000000, "bad lexical length");
            std::string text(size*multiplier, '\0');
            require(bool(data.read(text.data(), text.size())), "short lexical record");
            return text;
        };
        auto fill = [&](Tx* tx) {
            for (std::size_t j = 0; j < cfg["lexical"]["vocab"].get<std::size_t>(); ++j) {
                auto term = read(1);
                auto payload = read(12);
                if (tx) words->insert_or_assign(term, payload, *tx);
                else lex.emplace(std::move(term), std::move(payload));
            }
        };
        if (conn) {
            auto tx = conn->transaction(TxMode::WRITABLE);
            fill(&tx);
            tx.commit();
        } else fill(nullptr);
        require(data.peek() == EOF, "unconsumed terms");
    }
    if (conn) {
        auto tx = conn->transaction(TxMode::WRITABLE);
        meta->insert_or_assign("input", expected, tx);
        tx.commit();
    }
    result["ingest_us"] = elapsed(t);
}

} // namespace screen
