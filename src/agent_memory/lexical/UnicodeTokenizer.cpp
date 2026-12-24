#include "UnicodeTokenizer.hpp"

#include "StandardTokenizer.hpp"

#include <cstdlib>
#include <limits>
#include <memory>
#include <stdexcept>
#include <utility>

#if AGENT_MEMORY_ENABLE_UTF8PROC
#include <utf8proc.h>
#endif

namespace agent_memory {

    bool UnicodeTokenizer::available() noexcept {
        return AGENT_MEMORY_ENABLE_UTF8PROC != 0;
    }

    UnicodeTokenizer::UnicodeTokenizer(UnicodeForm form, bool case_fold)
        : m_form(form), m_case_fold(case_fold) {
        if(!available()) throw std::logic_error("Unicode tokenization requires utf8proc");
        if(form != UnicodeForm::NFC && form != UnicodeForm::NFKC)
            throw std::invalid_argument("Unsupported Unicode lookup form");
    }

    std::string UnicodeTokenizer::fingerprint(const TokenizeOptions& options) const {
#if AGENT_MEMORY_ENABLE_UTF8PROC
        return std::string("am:unicode/v1:standard/v1:utf8proc/") + utf8proc_version()
            + ":ucd/" + utf8proc_unicode_version() + (m_form == UnicodeForm::NFC ? ":nfc" : ":nfkc")
            + (m_case_fold ? ":fold" : ":no-fold")
            + (options.lowercase_ascii ? ":lower" : ":keep")
            + (options.emit_symbol_tokens ? ":symbols" : ":no-symbols")
            + (options.emit_identifier_parts ? ":parts" : ":whole");
#else
        (void)options;
        throw std::logic_error("Unicode tokenization requires utf8proc");
#endif
    }

#if AGENT_MEMORY_ENABLE_UTF8PROC
namespace {

    std::string normalized(std::string_view text, UnicodeForm form, bool fold) {
        const auto flags = UTF8PROC_STABLE | UTF8PROC_COMPOSE
            | (fold ? UTF8PROC_CASEFOLD : 0) | (form == UnicodeForm::NFKC ? UTF8PROC_COMPAT : 0);
        utf8proc_uint8_t* mapped = nullptr;
        const auto length = utf8proc_map(reinterpret_cast<const utf8proc_uint8_t*>(text.data()),
            static_cast<utf8proc_ssize_t>(text.size()), &mapped, static_cast<utf8proc_option_t>(flags));
        std::unique_ptr<utf8proc_uint8_t, decltype(&std::free)> owned(mapped, std::free);
        if(length == UTF8PROC_ERROR_NOMEM) throw std::bad_alloc();
        if(length < 0) throw std::invalid_argument("Invalid Unicode token");
        return {reinterpret_cast<const char*>(mapped), static_cast<std::size_t>(length)};
    }

} // namespace
#endif

    TokenizationResult UnicodeTokenizer::tokenize(std::string_view text, const TokenizeOptions& options) const {
#if AGENT_MEMORY_ENABLE_UTF8PROC
        if(text.size() > static_cast<std::size_t>((std::numeric_limits<utf8proc_ssize_t>::max)()))
            throw std::length_error("Unicode input too large");
        TokenizationResult output;
        const StandardTokenizer standard;
        std::size_t start = 0;
        const auto flush = [&](std::size_t end) {
            if(end == start) return;
            auto part = standard.tokenize(text.substr(start, end - start), options);
            for(auto& token : part.tokens) {
                token.text = normalized(token.text, m_form, m_case_fold);
                token.source_range.offset += start;
                token.position = output.tokens.size();
                output.tokens.push_back(std::move(token));
            }
        };
        std::size_t at = 0;
        while(at < text.size()) {
            if(static_cast<unsigned char>(text[at]) < 128) {
                ++at;
                continue;
            }
            utf8proc_int32_t point = 0;
            const auto used = utf8proc_iterate(reinterpret_cast<const utf8proc_uint8_t*>(text.data() + at),
                static_cast<utf8proc_ssize_t>(text.size() - at), &point);
            if(used <= 0) throw std::invalid_argument("Invalid UTF-8 input");
            const auto width = static_cast<std::size_t>(used);
            const auto category = utf8proc_category(point);
            const bool symbol = category >= UTF8PROC_CATEGORY_PC && category <= UTF8PROC_CATEGORY_SO;
            if(symbol || (category >= UTF8PROC_CATEGORY_ZS && category <= UTF8PROC_CATEGORY_CF)) {
                flush(at);
                if(symbol && options.emit_symbol_tokens) {
                    output.tokens.push_back({normalized(text.substr(at, width), m_form, m_case_fold),
                        {at, width}, output.tokens.size(), TokenKind::Symbol});
                }
                start = at + width;
            }
            at += width;
        }
        flush(text.size());
        return output;
#else
        (void)text;
        (void)options;
        throw std::logic_error("Unicode tokenization requires utf8proc");
#endif
    }

} // namespace agent_memory
