#pragma once
#include <optional>
#include <string_view>
#include <charconv>
#include <cmath>
#include <locale>
#include <sstream>
#include <string>
#include <type_traits>
namespace offline {
// Strict ASCII decimal grammar, independent of the process locale. The floating
// from_chars overload is unavailable before macOS 26 in this toolchain.
template <class T> std::optional<T> parseNumber(std::string_view text) {
    if (text.empty())
        return {};
    T value{};
    if constexpr (std::is_integral_v<T>) {
        const auto result = std::from_chars(text.data(), text.data() + text.size(), value);
        if (result.ec != std::errc{} || result.ptr != text.data() + text.size())
            return {};
    } else {
        std::size_t i = text[0] == '-' ? 1 : 0, digits = 0;
        bool nonzero = false;
        const auto scan = [&] {
            while (i < text.size() && text[i] >= '0' && text[i] <= '9') {
                nonzero = nonzero || text[i] != '0';
                ++i;
                ++digits;
            }
        };
        scan();
        if (i < text.size() && text[i] == '.') {
            ++i;
            scan();
        }
        if (digits == 0)
            return {};
        if (i < text.size() && (text[i] == 'e' || text[i] == 'E')) {
            ++i;
            if (i < text.size() && (text[i] == '+' || text[i] == '-'))
                ++i;
            const auto start = i;
            while (i < text.size() && text[i] >= '0' && text[i] <= '9')
                ++i;
            if (i == start)
                return {};
        }
        if (i != text.size())
            return {};
        std::istringstream stream{std::string(text)};
        stream.imbue(std::locale::classic());
        long double wide{};
        stream >> std::noskipws >> wide;
        // libc++ reports ERANGE for a representable subnormal as failbit too.
        // Keep that finite result; true underflow to zero is rejected below.
        const bool subnormal = std::fpclassify(wide) == FP_SUBNORMAL;
        if (stream.bad() || (stream.fail() && !subnormal) || !stream.eof() || !std::isfinite(wide))
            return {};
        value = static_cast<T>(wide);
        if (!std::isfinite(value) || (value == 0 && nonzero))
            return {};
    }
    return value;
}
} // namespace offline
