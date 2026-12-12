#include <agent_memory/domain/Sha256.hpp>

#include <iostream>
#include <stdexcept>
#include <string>
#include <utility>

namespace {
std::string hex(const std::array<std::uint8_t, 32>& digest) {
    constexpr char digits[] = "0123456789abcdef";
    std::string result;
    for(const auto byte : digest) { result += digits[byte >> 4]; result += digits[byte & 15]; }
    return result;
}
void expect(bool condition) { if(!condition) throw std::runtime_error("SHA-256 known-answer/incremental mismatch"); }
} // namespace

int main() {
    try {
        expect(hex(agent_memory::sha256("abc")) == "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");
        expect(hex(agent_memory::sha256(std::string(1000000, 'a'))) ==
            "cdc76e5c9914fb9281a1c7e284d73e67f1809a48a497200e046d39ccc7112cd0");
        // Independent expected bytes computed with Python hashlib, not the C++ implementation.
        const std::pair<std::size_t, const char*> vectors[] = {
            {0, "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855"},
            {1, "6e340b9cffb37a989ca544e6bb780a2c78901d3fb33738768511a30617afa01d"},
            {55, "463eb28e72f82e0a96c0a4cc53690c571281131f672aa229e0d45ae59b598b59"},
            {56, "da2ae4d6b36748f2a318f23e7ab1dfdf45acdc9d049bd80e59de82a60895f562"},
            {63, "29af2686fd53374a36b0846694cc342177e428d1647515f078784d69cdb9e488"},
            {64, "fdeab9acf3710362bd2658cdc9a29e8f9c757fcf9811603a8c447cd1d9151108"},
            {65, "4bfd2c8b6f1eec7a2afeb48b934ee4b2694182027e6d0fc075074f2fabb31781"},
            {127, "92ca0fa6651ee2f97b884b7246a562fa71250fedefe5ebf270d31c546bfea976"},
            {128, "471fb943aa23c511f6f72f8d1652d9c880cfa392ad80503120547703e56a2be5"},
            {129, "5099c6a56203f9687f7d33f4bfdf576d31dc91f6b695ecea38b2770c87631135"},
            {1024, "785b0751fc2c53dc14a4ce3d800e69ef9ce1009eb327ccf458afe09c242c26c9"}};
        for(const auto& item : vectors) {
            std::string bytes(item.first, '\0');
            for(std::size_t i = 0; i < bytes.size(); ++i) bytes[i] = static_cast<char>(i % 256);
            expect(hex(agent_memory::sha256(bytes)) == item.second);
            for(std::size_t split = 0; split <= bytes.size(); ++split) {
                agent_memory::Sha256Accumulator prefix;
                prefix.update(std::string_view(bytes).substr(0, split));
                const auto before = prefix.finish();
                auto clone = prefix;
                clone.update(std::string_view(bytes).substr(split));
                expect(hex(clone.finish()) == item.second && prefix.finish() == before);
                prefix.update({});
                prefix.update(std::string_view(bytes).substr(split));
                expect(hex(prefix.finish()) == item.second);
            }
        }
        std::cout << "SHA-256 known answers, binary boundaries and copied incremental state: PASS\n";
    } catch(const std::exception& error) { std::cerr << error.what() << '\n'; return 1; }
}
