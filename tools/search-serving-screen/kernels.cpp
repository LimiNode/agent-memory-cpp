// The historical AVX2 implementation has internal linkage in a stand-alone
// benchmark. Keep it intact, isolated here; do not build a second dot loop.
// The archived entry point is not part of this executable's interface.
[[maybe_unused]] static int archived_full_corpus_main(int, char**);
#define main archived_full_corpus_main
#include "../agent-memory-bench/native-full-corpus-codec-benchmark.cpp"
#undef main

namespace screen {
float score_i8(const std::int8_t* v, float inverse_length, const float* query, bool scalar) {
    return scalar ? score_int8_float_scalar(v, inverse_length, query)
                  : score_int8_float_avx2(v, inverse_length, query);
}
} // namespace screen
