#include "bessel/application/preset_bank.hpp"
#include <algorithm>
#include <atomic>
#include <cerrno>
#include <chrono>
#include <limits>
#include <stdexcept>
#include <thread>
#include <fcntl.h>
#include <sys/file.h>
#include <sys/stat.h>
#include <unistd.h>

namespace bessel {
namespace {
constexpr std::string_view indexMagic = "BESBANK\n";
constexpr std::uint32_t indexVersion = 1;
constexpr auto lockWait = std::chrono::milliseconds(250);
class BankError : public std::runtime_error {
  public:
    BankError(std::string code, std::string message)
        : std::runtime_error(std::move(message)), code(std::move(code)) {}
    std::string code;
};
void require(bool okay, const char *code, const char *message) {
    if (!okay) throw BankError(code, message);
}
template <class T> CodecResult<T> failure(const std::exception &e) {
    const auto *bank = dynamic_cast<const BankError *>(&e);
    return {std::nullopt, {{bank ? bank->code : "bank.io", {}, {}, e.what()}}};
}
class File {
  public:
    explicit File(int fd = -1) : fd_(fd) {}
    ~File() { if (fd_ >= 0) ::close(fd_); }
    File(const File &) = delete;
    File &operator=(const File &) = delete;
    int get() const { return fd_; }
    int release() noexcept { const auto fd = fd_; fd_ = -1; return fd; }
    bool close() {
        const auto fd = fd_; fd_ = -1;
        return fd < 0 || ::close(fd) == 0;
    }
  private:
    int fd_;
};
class LibraryLock {
  public:
    explicit LibraryLock(const std::filesystem::path &root)
        : file_(openLock(root)) {
        const auto deadline = std::chrono::steady_clock::now() + lockWait;
        for (;;) {
            if (::flock(file_.get(), LOCK_EX | LOCK_NB) == 0) return;
            require(errno == EWOULDBLOCK || errno == EAGAIN || errno == EINTR,
                    "bank.io", "cannot lock preset library");
            require(std::chrono::steady_clock::now() < deadline,
                    "bank.busy", "preset library is busy; retry the operation");
            std::this_thread::sleep_for(std::chrono::milliseconds(2));
        }
    }
  private:
    static int openLock(const std::filesystem::path &root) {
        require(!root.empty() && root.native().find('\0') == std::string::npos,
                "bank.path", "invalid preset library path");
        std::filesystem::create_directories(root);
        const auto fd = ::open((root / ".bessel-bank.lock").c_str(),
                               O_CREAT | O_RDWR | O_CLOEXEC | O_NOFOLLOW, 0600);
        require(fd >= 0, "bank.io", "cannot open preset library lock");
        File owned(fd);
        struct stat status{};
        require(::fstat(fd, &status) == 0 && S_ISREG(status.st_mode),
                "bank.io", "preset library lock must be a regular file");
        return owned.release();
    }
    File file_;
};
std::string readBounded(const std::filesystem::path &path, std::size_t limit, const char *code) {
    File file(::open(path.c_str(), O_RDONLY | O_CLOEXEC | O_NOFOLLOW | O_NONBLOCK));
    require(file.get() >= 0, code, "cannot open preset library file");
    struct stat status{};
    require(::fstat(file.get(), &status) == 0 && S_ISREG(status.st_mode),
            code, "preset library file must be a regular file");
    require(status.st_size >= 0 && static_cast<std::uint64_t>(status.st_size) <= limit,
            code, "preset library file exceeds byte budget");
    std::string bytes;
    bytes.reserve(static_cast<std::size_t>(status.st_size));
    char buffer[8192];
    for (;;) {
        const auto count = ::read(file.get(), buffer, sizeof buffer);
        if (count < 0 && errno == EINTR) continue;
        require(count >= 0, code, "cannot read preset library file");
        if (count == 0) break;
        require(static_cast<std::size_t>(count) <= limit - bytes.size(),
                code, "preset library file exceeds byte budget");
        bytes.append(buffer, static_cast<std::size_t>(count));
    }
    return bytes;
}
bool validHash(std::string_view hash) {
    if (hash.size() != 64) return false;
    for (const char c : hash)
        if (!(c >= '0' && c <= '9') && !(c >= 'a' && c <= 'f')) return false;
    return true;
}
bool validName(std::string_view name) {
    if (name.empty() || name.size() > 256) return false;
    for (std::size_t i = 0; i < name.size();) {
        const auto first = static_cast<unsigned char>(name[i++]);
        std::uint32_t cp = first;
        unsigned continuation = 0;
        std::uint32_t minimum = 0;
        if (first <= 0x7f) {}
        else if (first >= 0xc2 && first <= 0xdf) { cp = first & 0x1f; continuation = 1; minimum = 0x80; }
        else if (first >= 0xe0 && first <= 0xef) { cp = first & 0x0f; continuation = 2; minimum = 0x800; }
        else if (first >= 0xf0 && first <= 0xf4) { cp = first & 0x07; continuation = 3; minimum = 0x10000; }
        else return false;
        if (name.size() - i < continuation) return false;
        for (unsigned j = 0; j < continuation; ++j) {
            const auto next = static_cast<unsigned char>(name[i++]);
            if ((next & 0xc0) != 0x80) return false;
            cp = (cp << 6) | (next & 0x3f);
        }
        if (cp < minimum || cp > 0x10ffff || (cp >= 0xd800 && cp <= 0xdfff) ||
            cp < 0x20 || (cp >= 0x7f && cp <= 0x9f)) return false;
    }
    return true;
}
void appendInteger(std::string &bytes, std::uint64_t value, unsigned size) {
    for (unsigned i = 0; i < size; ++i) bytes.push_back(static_cast<char>((value >> (i * 8)) & 0xff));
}
class Reader {
  public:
    explicit Reader(std::string_view bytes) : bytes_(bytes) {}
    std::string_view take(std::size_t count) {
        require(count <= bytes_.size(), "bank.index", "truncated preset bank index");
        const auto part = bytes_.substr(0, count); bytes_.remove_prefix(count); return part;
    }
    std::uint64_t integer(unsigned size) {
        const auto bytes = take(size); std::uint64_t value = 0;
        for (unsigned i = 0; i < size; ++i)
            value |= static_cast<std::uint64_t>(static_cast<unsigned char>(bytes[i])) << (i * 8);
        return value;
    }
    bool empty() const { return bytes_.empty(); }
  private:
    std::string_view bytes_;
};
std::string encodeIndex(const PresetBankSnapshot &snapshot) {
    std::string body;
    appendInteger(body, snapshot.revision, 8);
    appendInteger(body, presetBankSlotCount, 4);
    for (const auto &slot : snapshot.slots) {
        body.push_back(slot ? 1 : 0);
        if (!slot) continue;
        appendInteger(body, slot->token.revision, 8);
        body += slot->token.contentHash;
        appendInteger(body, slot->name.size(), 4); body += slot->name;
    }
    std::string bytes(indexMagic); appendInteger(bytes, indexVersion, 4);
    bytes += sha256(body); bytes += body;
    require(bytes.size() <= maxPresetBankIndexBytes, "bank.index", "preset bank index exceeds byte budget");
    return bytes;
}
PresetBankSnapshot decodeIndex(std::string_view bytes) {
    Reader header(bytes);
    require(header.take(indexMagic.size()) == indexMagic, "bank.index", "invalid preset bank index magic");
    require(header.integer(4) == indexVersion, "bank.version", "unsupported preset bank index version");
    const auto checksum = header.take(64);
    const auto body = bytes.substr(indexMagic.size() + 4 + 64);
    require(checksum == sha256(body), "bank.index", "preset bank index checksum mismatch");
    Reader reader(body);
    PresetBankSnapshot snapshot;
    snapshot.revision = reader.integer(8);
    require(reader.integer(4) == presetBankSlotCount, "bank.index", "invalid preset bank slot count");
    std::uint64_t newest = 0;
    for (auto &slot : snapshot.slots) {
        const auto occupied = reader.integer(1);
        require(occupied <= 1, "bank.index", "invalid preset bank occupancy");
        if (!occupied) continue;
        PresetBankEntry entry;
        entry.token.revision = reader.integer(8);
        entry.token.contentHash = reader.take(64);
        const auto length = reader.integer(4);
        require(length <= 256, "bank.index", "preset bank name exceeds byte budget");
        entry.name = reader.take(static_cast<std::size_t>(length));
        require(validName(entry.name) && validHash(entry.token.contentHash) &&
                    entry.token.revision > 0 && entry.token.revision <= snapshot.revision,
                "bank.index", "invalid preset bank entry");
        newest = std::max(newest, entry.token.revision);
        slot = std::move(entry);
    }
    require(reader.empty() && newest == snapshot.revision,
            "bank.index", "invalid preset bank revision or trailing data");
    return snapshot;
}
std::filesystem::path indexPath(const std::filesystem::path &root) { return root / "index.bessel-bank"; }
std::filesystem::path blobPath(const std::filesystem::path &root, std::string_view hash) {
    require(validHash(hash), "bank.blob", "invalid preset blob hash");
    return root / "blobs" / (std::string(hash) + ".preset");
}
PresetBankSnapshot readIndex(const std::filesystem::path &root) {
    const auto index = indexPath(root), blobs = root / "blobs";
    const auto indexStatus = std::filesystem::symlink_status(index);
    if (indexStatus.type() == std::filesystem::file_type::not_found) {
        // An initialized bank always owns this directory, even when no presets
        // have been saved. Thus deleting its index cannot reset it to empty.
        require(std::filesystem::symlink_status(blobs).type() == std::filesystem::file_type::not_found,
                "bank.index", "preset bank index is missing from an existing library");
        require(std::filesystem::create_directory(blobs), "bank.io", "cannot initialize preset blob directory");
        const auto initial = encodeIndex({});
        const auto diagnostics = atomicSave(index, initial);
        if (!diagnostics.empty()) {
            std::error_code ignored; std::filesystem::remove(blobs, ignored);
            throw BankError("bank.index", "cannot initialize preset bank index");
        }
    }
    require(std::filesystem::symlink_status(blobs).type() == std::filesystem::file_type::directory,
            "bank.blob", "preset blob directory is missing or invalid");
    return decodeIndex(readBounded(index, maxPresetBankIndexBytes, "bank.index"));
}
PresetSlotToken tokenAt(const PresetBankSnapshot &snapshot, std::uint32_t slot) {
    return snapshot.slots[slot] ? snapshot.slots[slot]->token : PresetSlotToken{};
}
std::string readBlob(const std::filesystem::path &root, const PresetSlotToken &token) {
    auto bytes = readBounded(blobPath(root, token.contentHash), maxStateBytes, "bank.blob");
    require(sha256(bytes) == token.contentHash, "bank.blob", "preset blob checksum mismatch");
    return bytes;
}
LoadedBankPreset loadSlot(const std::filesystem::path &root, const PresetBankSnapshot &snapshot,
                          std::uint32_t slot) {
    require(snapshot.slots[slot].has_value(), "bank.empty", "preset slot is empty");
    const auto &entry = *snapshot.slots[slot];
    auto decoded = decodePreset(readBlob(root, entry.token));
    require(static_cast<bool>(decoded), "bank.blob", "preset blob is not a valid supported preset");
    return {slot, entry.name, std::move(*decoded.value), entry.token, snapshot.revision};
}
class OwnedStaging {
  public:
    explicit OwnedStaging(std::filesystem::path path) : path_(std::move(path)) {}
    ~OwnedStaging() { std::error_code ignored; std::filesystem::remove(path_, ignored); }
    const std::filesystem::path &path() const { return path_; }
  private:
    std::filesystem::path path_;
};
void publishBlob(const std::filesystem::path &root, std::string_view hash, std::string_view bytes,
                 AtomicSaveFailure failureMode) {
    const auto destination = blobPath(root, hash);
    static std::atomic<std::uint64_t> serial{};
    for (unsigned attempt = 0; attempt < 128; ++attempt) {
        const auto temp = root / "blobs" /
            (".staging-" + std::to_string(::getpid()) + "-" +
             std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()) + "-" +
             std::to_string(serial.fetch_add(1, std::memory_order_relaxed)));
        const auto fd = ::open(temp.c_str(), O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC | O_NOFOLLOW, 0600);
        if (fd < 0 && errno == EEXIST) continue;
        require(fd >= 0, "bank.blob", "cannot create owned preset staging file");
        OwnedStaging owned(temp); File file(fd);
        const auto count = failureMode == AtomicSaveFailure::duringWrite ? bytes.size() / 2 : bytes.size();
        std::size_t written = 0;
        while (written < count) {
            const auto n = ::write(fd, bytes.data() + written, count - written);
            if (n < 0 && errno == EINTR) continue;
            require(n > 0, "bank.blob", "cannot write preset staging file");
            written += static_cast<std::size_t>(n);
        }
        require(failureMode != AtomicSaveFailure::duringWrite, "bank.blob", "injected blob write failure");
        require(file.close(), "bank.blob", "cannot close preset staging file");
        require(failureMode != AtomicSaveFailure::beforeRename, "bank.blob", "injected blob pre-publication failure");
        if (failureMode == AtomicSaveFailure::rename) {
            // Same public failure enum; publication here uses a hard link,
            // deliberately attempting an invalid destination for a real error.
            require(::link(temp.c_str(), (temp / "invalid-child").c_str()) == 0,
                    "bank.blob", "injected blob publication failure");
        } else {
            const auto result = ::link(temp.c_str(), destination.c_str());
            require(result == 0 || errno == EEXIST, "bank.blob", "cannot publish immutable preset blob");
        }
        // Existing content-addressed destinations are never replaced. Verify
        // both new publication and duplicates before allowing the index commit.
        require(readBounded(destination, maxStateBytes, "bank.blob") == bytes,
                "bank.blob", "existing preset blob differs from its content address");
        return;
    }
    throw BankError("bank.blob", "preset staging name collision budget exhausted");
}
} // namespace

PresetBank::PresetBank(std::filesystem::path root) : root_(std::move(root)) {}
CodecResult<PresetBankSnapshot> PresetBank::refresh() const {
    try {
        LibraryLock lock(root_);
        return {readIndex(root_), {}};
    } catch (const std::exception &e) { return failure<PresetBankSnapshot>(e); }
}
CodecResult<LoadedBankPreset> PresetBank::readSlot(
    std::uint32_t slot, std::optional<PresetSlotToken> expected) const {
    try {
        require(slot < presetBankSlotCount, "bank.slot", "preset slot must be in 001..120");
        LibraryLock lock(root_);
        const auto snapshot = readIndex(root_);
        require(!expected || *expected == tokenAt(snapshot, slot),
                "bank.conflict", "preset slot changed; refresh and choose it again");
        return {loadSlot(root_, snapshot, slot), {}};
    } catch (const std::exception &e) { return failure<LoadedBankPreset>(e); }
}
namespace {
std::filesystem::path extraPath(const std::filesystem::path &root, std::string_view name) {
    const std::filesystem::path file{std::string(name)};
    require(!name.empty() && file.filename() == file && name != "." && name != ".." &&
                name != "index.bessel-bank" && name != ".bessel-bank.lock" && name != "blobs",
            "bank.extra", "library file must be a plain name beside the presets");
    return root / file;
}
} // namespace
CodecResult<std::string> PresetBank::readExtra(std::string_view name) const {
    try {
        const auto path = extraPath(root_, name);
        LibraryLock lock(root_);
        readIndex(root_); // Only in a library.
        if (std::filesystem::symlink_status(path).type() == std::filesystem::file_type::not_found)
            return {std::string{}, {}};
        return {readBounded(path, maxPresetBankIndexBytes, "bank.extra"), {}};
    } catch (const std::exception &e) { return failure<std::string>(e); }
}
std::vector<Diagnostic> PresetBank::writeExtra(std::string_view name, std::string_view bytes) const {
    try {
        const auto path = extraPath(root_, name);
        require(bytes.size() <= maxPresetBankIndexBytes, "bank.extra", "library file is too large");
        LibraryLock lock(root_);
        readIndex(root_);
        return atomicSave(path, bytes);
    } catch (const std::exception &e) { return failure<std::string>(e).diagnostics; }
}
std::vector<Diagnostic> PresetBank::replaceExtra(std::string_view name, std::string_view expected,
                                                 std::string_view bytes) const {
    try {
        const auto path = extraPath(root_, name);
        require(bytes.size() <= maxPresetBankIndexBytes, "bank.extra", "library file is too large");
        LibraryLock lock(root_);
        readIndex(root_);
        const bool missing = std::filesystem::symlink_status(path).type() == std::filesystem::file_type::not_found;
        const auto current = missing ? std::string{} : readBounded(path, maxPresetBankIndexBytes, "bank.extra");
        require(current == expected, "bank.conflict", "library file changed; read it again");
        return atomicSave(path, bytes);
    } catch (const std::exception &e) { return failure<std::string>(e).diagnostics; }
}
SaveSlotResult PresetBank::saveSlot(const SaveSlotRequest &request) const {
    bool indexCommitted = false;
    try {
        require(request.slot < presetBankSlotCount, "bank.slot", "preset slot must be in 001..120");
        require(validName(request.name), "bank.name", "preset name must be 1..256 UTF-8 bytes without control characters");
        auto encoded = encodePreset(request.preset);
        if (!encoded) return {std::nullopt, std::move(encoded.diagnostics)};
        const auto hash = sha256(*encoded.value);
        LibraryLock lock(root_);
        auto snapshot = readIndex(root_);
        require(request.expected == tokenAt(snapshot, request.slot),
                "bank.conflict", "preset slot changed; refresh and confirm the current target");
        require(!snapshot.slots[request.slot] || request.replaceOccupied,
                "bank.occupied", "occupied preset slot requires explicit replacement");
        require(snapshot.revision < std::numeric_limits<std::uint64_t>::max(),
                "bank.revision", "preset bank revision exhausted");
        publishBlob(root_, hash, *encoded.value, request.options.blobFailure);
        const PresetSlotToken token{++snapshot.revision, hash};
        snapshot.slots[request.slot] = PresetBankEntry{request.name, token};
        const auto index = encodeIndex(snapshot);
        auto diagnostics = atomicSave(indexPath(root_), index, {request.options.indexFailure, std::nullopt});
        if (!diagnostics.empty()) return {std::nullopt, std::move(diagnostics)};
        indexCommitted = true;
        const auto readback = readIndex(root_);
        require(encodeIndex(readback) == index, "bank.readback", "committed preset index readback differs");
        const auto loaded = loadSlot(root_, readback, request.slot);
        require(loaded.token == token && readBlob(root_, token) == *encoded.value,
                "bank.readback", "committed preset payload readback differs");
        return {SavedBankPreset{readback, request.slot, token}, {}};
    } catch (const std::exception &e) {
        if (indexCommitted)
            return failure<SavedBankPreset>(BankError(
                "bank.readback", std::string("Preset index committed but verification failed; refresh the library before retrying: ") + e.what()));
        return failure<SavedBankPreset>(e);
    }
}
} // namespace bessel
