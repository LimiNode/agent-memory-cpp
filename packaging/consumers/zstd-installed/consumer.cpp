#include <agent_memory/storage/FramedZstdCodec.hpp>

#include <iostream>
#include <stdexcept>
#include <string>

int main() {
    const std::string source = "installed zstd consumer\n";
    agent_memory::FramedZstdOptions options;
    options.frame_bytes = 8;
    options.max_decoded_bytes = 1024;
    options.max_frame_bytes = 1024;
    const auto encoded = agent_memory::encode_framed_zstd(source, false, options);
    const auto decoded = agent_memory::decode_framed_zstd(encoded.bytes, options);
    if(decoded.bytes != source || decoded.artifact_id != encoded.artifact_id)
        throw std::runtime_error("installed Zstd consumer round-trip failed");
    std::cout << "installed zstd consumer: PASS\n";
    return 0;
}
