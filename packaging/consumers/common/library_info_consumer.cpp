#include <agent_memory.hpp>

#include <iostream>

int main() {
#ifdef AGENT_MEMORY_EXPECT_UNICODE
    if(agent_memory::UnicodeTokenizer::available() != (AGENT_MEMORY_EXPECT_UNICODE != 0)) return 2;
    if(agent_memory::UnicodeTokenizer::available()) {
        const auto tokens = agent_memory::UnicodeTokenizer{}.tokenize(u8"Stra\u00dfe");
        if(tokens.size() != 1 || tokens.tokens.front().text != "strasse") return 3;
    }
#endif
    const auto& version = agent_memory::library_version();
#if !defined(AGENT_MEMORY_EXPECTED_VERSION_MAJOR) \
    || !defined(AGENT_MEMORY_EXPECTED_VERSION_MINOR) \
    || !defined(AGENT_MEMORY_EXPECTED_VERSION_PATCH)
#error "The packaging consumer must declare the package version"
#endif
    if(agent_memory::library_name() != "Agent Memory C++"
        || version.major != AGENT_MEMORY_EXPECTED_VERSION_MAJOR
        || version.minor != AGENT_MEMORY_EXPECTED_VERSION_MINOR
        || version.patch != AGENT_MEMORY_EXPECTED_VERSION_PATCH) {
        return 1;
    }
    std::cout << agent_memory::library_name() << " "
        << version.major << "." << version.minor << "." << version.patch << "\n";
    return 0;
}
