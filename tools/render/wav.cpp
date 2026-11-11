#include "wav.hpp"
#include <array>
#include <bit>
#include <cmath>
#include <fstream>
#include <limits>
#include <stdexcept>
#include <sstream>
#include <string>
namespace offline {
namespace {
std::uint32_t u32(const unsigned char *p) {
    return std::uint32_t(p[0]) | std::uint32_t(p[1]) << 8 | std::uint32_t(p[2]) << 16 |
           std::uint32_t(p[3]) << 24;
}
std::uint16_t u16(const unsigned char *p) { return std::uint16_t(p[0]) | std::uint16_t(p[1]) << 8; }
void put(std::ostream &s, std::uint32_t v, int n) {
    for (int i = 0; i < n; ++i)
        s.put(static_cast<char>((v >> (i * 8)) & 255));
}
void exact(std::istream &in, unsigned char *p, std::size_t n) {
    if (!in.read(reinterpret_cast<char *>(p), static_cast<std::streamsize>(n)))
        throw std::runtime_error("truncated WAV");
}
} // namespace
static Wav readStream(std::istream &in, std::uint64_t size) {
    if (size < 12 || size > 512 * 1024 * 1024ULL)
        throw std::runtime_error("WAV size outside supported limit (512 MiB)");
    std::array<unsigned char, 16> h{};
    exact(in, h.data(), 12);
    if (std::string(reinterpret_cast<char *>(h.data()), 4) != "RIFF" ||
        std::string(reinterpret_cast<char *>(h.data() + 8), 4) != "WAVE")
        throw std::runtime_error("only RIFF little-endian WAV is supported (no RF64/compression)");
    if (std::uint64_t(u32(h.data() + 4)) + 8 != size)
        throw std::runtime_error("RIFF length does not match file size");
    Wav wav;
    bool fmt = false, data = false;
    std::uint16_t format = 0, bits = 0, align = 0;
    std::uint64_t dataPos = 0, dataSize = 0, pos = 12;
    while (pos < size) {
        if (size - pos < 8)
            throw std::runtime_error("truncated WAV chunk header");
        exact(in, h.data(), 8);
        auto len = u32(h.data() + 4);
        auto tag = std::string(reinterpret_cast<char *>(h.data()), 4);
        pos += 8;
        const auto padded = std::uint64_t(len) + (len & 1);
        if (padded > size - pos)
            throw std::runtime_error("WAV chunk exceeds RIFF boundary");
        if (tag == "fmt ") {
            if (fmt || len < 16)
                throw std::runtime_error("invalid/duplicate WAV fmt chunk");
            fmt = true;
            exact(in, h.data(), 16);
            format = u16(h.data());
            wav.channels = u16(h.data() + 2);
            wav.sampleRate = u32(h.data() + 4);
            auto rate = u32(h.data() + 8);
            align = u16(h.data() + 12);
            bits = u16(h.data() + 14);
            if (!((format == 3 && bits == 32) || (format == 1 && bits == 16)))
                throw std::runtime_error(
                    "only IEEE float32 format 3 and PCM16 format 1 WAV supported");
            if (wav.channels < 1 || wav.channels > 8 || wav.sampleRate < 8000 ||
                wav.sampleRate > 384000 || align != wav.channels * (bits / 8) ||
                rate != std::uint64_t(wav.sampleRate) * align)
                throw std::runtime_error("invalid WAV channels/rate/block alignment");
        } else if (tag == "data") {
            if (data)
                throw std::runtime_error("duplicate WAV data chunk");
            data = true;
            dataPos = pos;
            dataSize = len;
        }
        in.seekg(static_cast<std::streamoff>(pos + padded));
        if (!in)
            throw std::runtime_error("invalid WAV seek");
        pos += padded;
    }
    if (!fmt || !data || dataSize % align)
        throw std::runtime_error("missing WAV fmt/data or incomplete frame");
    auto count = dataSize / (bits / 8);
    if (count > maxSamples)
        throw std::runtime_error("WAV exceeds 16777216 sample limit");
    wav.samples.resize(static_cast<std::size_t>(count));
    in.seekg(static_cast<std::streamoff>(dataPos));
    for (auto &sample : wav.samples) {
        exact(in, h.data(), bits / 8);
        sample = format == 3
                     ? std::bit_cast<float>(u32(h.data()))
                     : static_cast<float>(std::bit_cast<std::int16_t>(u16(h.data()))) / 32768.0f;
    }
    return wav;
}
Wav readWav(const std::filesystem::path &path) {
    std::ifstream in(path, std::ios::binary);
    if (!in) throw std::runtime_error("cannot open WAV: " + path.string());
    return readStream(in, std::filesystem::file_size(path));
}
Wav decodeWav(std::string_view bytes) {
    if (bytes.size() > 512 * 1024 * 1024ULL)
        throw std::runtime_error("WAV size outside supported limit (512 MiB)");
    std::istringstream in(std::string(bytes), std::ios::in | std::ios::binary);
    return readStream(in, bytes.size());
}
void writeWav(const std::filesystem::path &path, const Wav &wav) {
    if (wav.channels < 1 || wav.channels > 8 || wav.samples.size() % wav.channels ||
        wav.samples.size() > maxSamples || wav.sampleRate < 8000 || wav.sampleRate > 384000)
        throw std::runtime_error("invalid output WAV specification");
    for (float x : wav.samples)
        if (!std::isfinite(x))
            throw std::runtime_error("refusing non-finite WAV output");
    std::ofstream out(path, std::ios::binary | std::ios::trunc);
    if (!out)
        throw std::runtime_error("cannot write WAV: " + path.string());
    const auto bytes = static_cast<std::uint32_t>(wav.samples.size() * 4);
    out.write("RIFF", 4);
    put(out, 36 + bytes, 4);
    out.write("WAVEfmt ", 8);
    put(out, 16, 4);
    put(out, 3, 2);
    put(out, wav.channels, 2);
    put(out, wav.sampleRate, 4);
    put(out, wav.sampleRate * wav.channels * 4, 4);
    put(out, wav.channels * 4, 2);
    put(out, 32, 2);
    out.write("data", 4);
    put(out, bytes, 4);
    for (float x : wav.samples)
        put(out, std::bit_cast<std::uint32_t>(x), 4);
    out.close();
    if (!out)
        throw std::runtime_error("WAV write failed");
}
} // namespace offline
