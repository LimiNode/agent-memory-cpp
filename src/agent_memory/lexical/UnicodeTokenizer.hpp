#pragma once
#ifndef AGENT_MEMORY_HEADER_LEXICAL_UNICODE_TOKENIZER_HPP_INCLUDED
#define AGENT_MEMORY_HEADER_LEXICAL_UNICODE_TOKENIZER_HPP_INCLUDED

/// \file UnicodeTokenizer.hpp
/// \brief Optional Unicode lookup transform; original byte ranges are preserved.

#include "ITokenizer.hpp"

namespace agent_memory {

    /// Compatibility folding may change the meaning of identifiers. Opt in only.
    enum class UnicodeForm { NFC, NFKC };

    /// Split Unicode punctuation and separators, using the existing standard
    /// rules for identifiers, paths and numbers. Normalize each original span
    /// independently. This is not language segmentation or lemmatization.
    class UnicodeTokenizer final : public ITokenizer {
    public:
        /// Throws std::logic_error if the optional provider is not linked.
        explicit UnicodeTokenizer(UnicodeForm form = UnicodeForm::NFC, bool case_fold = true);
        [[nodiscard]] static bool available() noexcept;
        /// Specify the same options and fingerprint for indexing and lookup.
        [[nodiscard]] std::string fingerprint(const TokenizeOptions& options = {}) const;
        [[nodiscard]] TokenizationResult tokenize(
            std::string_view text, const TokenizeOptions& options = {}) const override;
    private:
        UnicodeForm m_form;
        bool m_case_fold;
    };

} // namespace agent_memory

#endif
