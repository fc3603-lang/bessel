#pragma once

#include <cstdint>
#include <stdexcept>
#include <string>
#include <string_view>

namespace offline {
// Accept Unicode scalar values encoded in their shortest UTF-8 form. Reject
// isolated continuations, truncation, overlong encodings, surrogates, and >U+10FFFF.
inline void requireUtf8(std::string_view text, std::string_view context) {
    const auto invalid = [&] {
        throw std::runtime_error(std::string(context) + " must contain valid UTF-8");
    };
    std::size_t i = 0;
    while (i < text.size()) {
        const auto first = static_cast<unsigned char>(text[i++]);
        if (first <= 0x7f)
            continue;
        unsigned remaining = 0;
        std::uint32_t codepoint = 0, minimum = 0;
        if (first >= 0xc2 && first <= 0xdf) {
            remaining = 1;
            codepoint = first & 0x1f;
            minimum = 0x80;
        } else if (first >= 0xe0 && first <= 0xef) {
            remaining = 2;
            codepoint = first & 0x0f;
            minimum = 0x800;
        } else if (first >= 0xf0 && first <= 0xf4) {
            remaining = 3;
            codepoint = first & 0x07;
            minimum = 0x10000;
        } else {
            invalid();
        }
        if (remaining > text.size() - i)
            invalid();
        while (remaining--) {
            const auto next = static_cast<unsigned char>(text[i++]);
            if ((next & 0xc0) != 0x80)
                invalid();
            codepoint = (codepoint << 6) | (next & 0x3f);
        }
        if (codepoint < minimum || codepoint > 0x10ffff ||
            (codepoint >= 0xd800 && codepoint <= 0xdfff))
            invalid();
    }
}
} // namespace offline
