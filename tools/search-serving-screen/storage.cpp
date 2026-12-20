#include "storage.hpp"

namespace screen {

void Store::ingest(const Json& cfg, const fs::path& input, const Adc& adc, Json& result) {
    std::ifstream source(cfg.at("docs").get<std::string>(), std::ios::binary);
    std::ifstream expected_codes;
    if (cfg.contains("codes")) expected_codes.open(cfg.at("codes").get<std::string>(), std::ios::binary);
    constexpr Id chunk = 16384;
    Vector rows(chunk*dim), row(dim);
    std::array<Bytes, 3> encoded;
    Json columns = Json::array();
    if (!conn) for (auto col : {fp, i8, thq}) ram[col].resize(n*stride[col]);
    for (auto col : {fp, i8, thq}) {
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
        for (auto col : {fp, i8, thq}) {
            auto start = Clock::now();
            if (col == fp) {
                std::memcpy(encoded[fp].data(), rows.data(), count*fp_bytes);
            } else if (col == i8) {
                for (Id i = 0; i < count; ++i) {
                    const auto* v = rows.data()+i*dim;
                    auto* bytes = encoded[i8].data()+i*i8_bytes;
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
                    std::memcpy(encoded[thq].data()+i*thq_bytes, code.data(), thq_bytes);
                }
                if (cfg.contains("codes"))
                    require(!std::memcmp(canonical.data(), encoded[thq].data(), count*thq_bytes),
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
            } else {
                std::memcpy(ram[col].data()+stride[col]*begin, encoded[col].data(), count*stride[col]);
            }
            columns[col]["write_us"].get_ref<double&>() += elapsed(start);
        }
    }
    result["columns"] = columns;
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
