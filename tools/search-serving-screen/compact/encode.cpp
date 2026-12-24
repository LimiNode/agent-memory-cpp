// Offline producer. No document file or collection encoder on the query path.
#include "../screen.hpp"
#include <agent_memory/index/PackedTq1Pq8ScorerInternal.hpp>
#include <agent_memory/index/Thq4IntervalAdcInternal.hpp>
#include <iostream>

int main(int argc, char** argv) try {
    using namespace screen;
    using namespace agent_memory::detail;
    require(argc == 7, "encode MODELS DOCS ORDINALS ROWS TQ_OUT INT8_OUT");
    const fs::path root(argv[1]);
    const auto n = std::stoul(argv[4]);
    require(n && n <= 1000000 && fs::file_size(argv[2]) == fp_bytes*n &&
            fs::file_size(argv[3]) == thq_bytes*n, "input size");
    require(!fs::exists(argv[5]) && !fs::exists(argv[6]) &&
            fs::absolute(argv[5]).lexically_normal() != fs::absolute(argv[6]).lexically_normal(), "new outputs required");
    Thq4IntervalAdc thq(load<Thq4IntervalAdc::Thresholds>(root/"thresholds",dim));
    PackedTq1Pq8Model model(load<float>(root/"base",dim*4),load<float>(root/"pq.book",8*256*48));
    std::ifstream docs(argv[2],std::ios::binary), bases(argv[3],std::ios::binary);
    std::ofstream tq(argv[5],std::ios::binary), quant(argv[6],std::ios::binary);
    Vector row(dim);
    Bytes code(thq_bytes);
    const auto start = Clock::now();
    for (Id i = 0; i < n; ++i) {
        require(docs.read(reinterpret_cast<char*>(row.data()),fp_bytes) &&
                bases.read(reinterpret_cast<char*>(code.data()),thq_bytes), "short input");
        require(thq.encode(row) == code, "different producer");
        const auto side = model.encode_side(row,code);
        tq.write(reinterpret_cast<const char*>(side.data()),side.size());
        float peak = 0;
        for (auto v : row) peak = std::max(peak,std::abs(v));
        const auto step = peak/127;
        require(step > 0, "zero vector");
        std::array<std::int8_t,dim> codes{};
        std::uint32_t squared = 0;
        for (std::size_t j = 0; j < dim; ++j) {
            codes[j] = static_cast<std::int8_t>(std::nearbyint(row[j]/step));
            squared += int(codes[j])*int(codes[j]);
        }
        const float inv = 1/std::sqrt(static_cast<float>(squared));
        quant.write(reinterpret_cast<const char*>(codes.data()),dim);
        quant.write(reinterpret_cast<const char*>(&inv),4);
        if (!(i%65536)) std::cerr << "row " << i << '\n';
    }
    tq.close();
    quant.close();
    require(tq && quant, "cannot save encoded rows");
    std::cout << Json{{"n",n},{"total_us",elapsed(start)}} << '\n';
    return 0;
} catch (const std::exception& e) {
    std::cerr << e.what() << '\n';
    return 1;
}
