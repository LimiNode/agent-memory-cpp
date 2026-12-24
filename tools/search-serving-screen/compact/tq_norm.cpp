#include "final.hpp"
#include <Tq1Transform.hpp>
#include <iostream>

int main(int argc, char** argv) try {
    using namespace screen;
    using namespace screen::compact;
    require(argc==5 && !fs::exists(argv[4]),"tq_norm CENTERS ORDINALS PQ64 NEW_TQ60");
    const auto centers = load<float>(argv[1],dim*4);
    const auto n = fs::file_size(argv[2])/96;
    require(n && n<=1000000,"row count");
    const auto base = load<Byte>(argv[2],n*96);
    const auto sides = load<Byte>(argv[3],n*64);
    std::ofstream out(argv[4],std::ios::binary);
    for (std::size_t i=0; i<n; ++i) {
        const auto* side = sides.data()+64*i;
        std::array<double,dim> signs{};
        for (std::size_t d=0; d<dim; ++d)
            signs[d] = (side[d/8]>>(d%8))&1 ? .7978846 : -.7978846;
        const auto residual = screen_tq::inverse_rotate(signs);
        double n2=0;
        for (std::size_t d=0; d<dim; ++d) {
            const auto code = (base[i*96+d/4]>>(2*(d%4)))&3;
            const auto v = centers[4*d+code]+residual[d]*number<float>(side+48);
            n2 += v*v;
        }
        const auto length = std::sqrt(n2);
        require(length>0 && std::isfinite(length),"TQ norm");
        out.write(reinterpret_cast<const char*>(side),52);
        out.write(reinterpret_cast<const char*>(&length),8);
    }
    out.close();
    require(bool(out),"TQ write");
    std::cout << n << " TQ norms verified\n";
    return 0;
} catch (const std::exception& e) {
    std::cerr << e.what() << '\n';
    return 1;
}
