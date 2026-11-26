#pragma once

// Files the desktop tests write: a private temporary folder and the reference
// cabinet IR that several tests load.

#include "support/test_harness.hpp"
#include <bit>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <string>
#include <system_error>
#include <unistd.h>
#include <vector>

namespace bessel::test {
// A new, empty folder under the system temporary directory, removed with its contents on destruction.
struct TemporaryDirectory {
    std::filesystem::path path;
    explicit TemporaryDirectory(const std::string &prefix) {
        auto pattern = (std::filesystem::temp_directory_path() / (prefix + "-XXXXXX")).string();
        std::vector<char> chars(pattern.begin(), pattern.end()); chars.push_back(0);
        CHECK(::mkdtemp(chars.data())); path = chars.data();
    }
    ~TemporaryDirectory() { std::error_code ignored; std::filesystem::remove_all(path, ignored); }
    TemporaryDirectory(const TemporaryDirectory &) = delete;
    TemporaryDirectory &operator=(const TemporaryDirectory &) = delete;
};

inline void appendLittle(std::string &bytes, std::uint32_t value, unsigned width) {
    for (unsigned n = 0; n < width; ++n) bytes.push_back(static_cast<char>(value >> (8 * n)));
}
// A mono 32-bit float WAV holding exactly these samples.
inline std::string floatWavBytes(const std::vector<float> &samples, unsigned rate = 48000) {
    const auto size = static_cast<std::uint32_t>(samples.size() * 4);
    std::string bytes = "RIFF"; appendLittle(bytes, 36 + size, 4); bytes += "WAVEfmt "; appendLittle(bytes, 16, 4);
    appendLittle(bytes, 3, 2); appendLittle(bytes, 1, 2); appendLittle(bytes, rate, 4); appendLittle(bytes, rate * 4, 4);
    appendLittle(bytes, 4, 2); appendLittle(bytes, 32, 2);
    bytes += "data"; appendLittle(bytes, size, 4);
    for (const float v : samples) appendLittle(bytes, std::bit_cast<std::uint32_t>(v), 4);
    return bytes;
}
// Three taps of unit energy (0.5, sqrt 0.375, -sqrt 0.375): played exactly as
// written; the first output sample and a steady level are both halved.
inline std::string halfCabWavBytes(unsigned rate = 48000) { return floatWavBytes({.5f, 0.61237244f, -0.61237244f}, rate); }
// Writes the bytes and returns the path as a string.
inline std::string writeTestFile(const std::filesystem::path &path, const std::string &bytes) {
    std::ofstream file(path, std::ios::binary);
    file.write(bytes.data(), static_cast<std::streamsize>(bytes.size())); CHECK(file);
    return path.string();
}
} // namespace bessel::test
