// FROZEN. Written together, used by both persons.
// Layout: 16-byte header, then optional extra header bytes, then fixed-size records.
//   header = magic "SRAG"(4) | version u16 | file type u16 | record count u32 | record size u32
//   record n lives at 16 + extraHeaderBytes + n * sizeof(T)
// extraHeaderBytes is 0 for every file except embeddings.bin (dim u32 + model id char[32] = 36).
// No internal locking: only the main worker writes.
#pragma once
#include <cstdint>
#include <cstring>
#include <fstream>
#include <string>
#include <type_traits>

struct FileHeader {
    char     magic[4];
    uint16_t version;
    uint16_t fileType;
    uint32_t recordCount;
    uint32_t recordSize;
};
static_assert(sizeof(FileHeader) == 16, "header must be exactly 16 bytes");

constexpr uint32_t kHeaderSize = 16;

enum class FileType : uint16_t {
    Config = 1, Users, Rooms, Members, Docs, Quizzes, Questions, Events,   // Person 2
    Chunks, Embeddings, TextHuf, Graph, Topics, Mastery, DocHuf            // Person 1
};

template<class T>
class BinaryFile {
    static_assert(std::is_trivially_copyable<T>::value,
                  "BinaryFile<T>: T must be a trivially copyable fixed-size record");
public:
    BinaryFile() = default;
    BinaryFile(const BinaryFile&) = delete;
    BinaryFile& operator=(const BinaryFile&) = delete;
    ~BinaryFile() { close(); }

    // Opens the file, creating it (with header) if missing.
    // false if magic, file type or record size do not match, or the file is truncated.
    bool open(const std::string& path, FileType type, uint16_t version = 1,
              uint32_t extraHeaderBytes = 0) {
        close();
        std::ios::openmode mode = std::ios::in | std::ios::out | std::ios::binary;
        f_.open(path, mode);
        if (!f_.is_open()) {
            f_.clear();
            std::ofstream c(path, std::ios::out | std::ios::binary | std::ios::trunc);
            if (!c) return false;
            FileHeader h{};
            std::memcpy(h.magic, "SRAG", 4);
            h.version = version;
            h.fileType = static_cast<uint16_t>(type);
            h.recordCount = 0;
            h.recordSize = sizeof(T);
            c.write(reinterpret_cast<const char*>(&h), sizeof h);
            std::string zeros(extraHeaderBytes, '\0');
            c.write(zeros.data(), static_cast<std::streamsize>(zeros.size()));
            c.close();
            f_.open(path, mode);
            if (!f_.is_open()) { f_.clear(); return false; }
        }
        FileHeader h{};
        f_.seekg(0);
        f_.read(reinterpret_cast<char*>(&h), sizeof h);
        bool ok = static_cast<bool>(f_) && std::memcmp(h.magic, "SRAG", 4) == 0 &&
                  h.fileType == static_cast<uint16_t>(type) && h.recordSize == sizeof(T);
        if (ok) {
            f_.seekg(0, std::ios::end);
            std::streamoff size = f_.tellg();
            std::streamoff need = static_cast<std::streamoff>(kHeaderSize) + extraHeaderBytes +
                                  static_cast<std::streamoff>(h.recordCount) * sizeof(T);
            ok = size >= need;
        }
        if (!ok) { f_.close(); f_.clear(); return false; }
        version_ = h.version; type_ = h.fileType; extra_ = extraHeaderBytes;
        count_ = h.recordCount;
        return true;
    }

    void close() {
        if (f_.is_open()) { f_.flush(); f_.close(); }
        f_.clear(); count_ = 0; extra_ = 0;
    }

    bool isOpen() const { return f_.is_open(); }
    uint32_t count() const { return count_; }
    uint16_t version() const { return version_; }

    // Read record n. false if n >= count().
    bool read(uint32_t n, T& out) {
        if (!isOpen() || n >= count_) return false;
        f_.clear();
        f_.seekg(pos(n));
        f_.read(reinterpret_cast<char*>(&out), sizeof(T));
        return static_cast<bool>(f_);
    }

    // Overwrite record n (n < count()); n == count() appends. false if n > count().
    bool write(uint32_t n, const T& rec) {
        if (!isOpen() || n > count_) return false;
        f_.clear();
        f_.seekp(pos(n));
        f_.write(reinterpret_cast<const char*>(&rec), sizeof(T));
        if (!f_) return false;
        if (n == count_) { ++count_; return writeCount(); }
        return true;
    }

    // Append a record, returns its index (or 0xFFFFFFFF on failure).
    uint32_t append(const T& rec) {
        uint32_t n = count_;
        return write(n, rec) ? n : 0xFFFFFFFFu;
    }

    void flush() { if (isOpen()) f_.flush(); }

    // Extra header area (embeddings.bin: dim + model id). len <= extraHeaderBytes.
    bool readExtra(void* buf, uint32_t len) {
        if (!isOpen() || len > extra_) return false;
        f_.clear(); f_.seekg(kHeaderSize);
        f_.read(static_cast<char*>(buf), len);
        return static_cast<bool>(f_);
    }
    bool writeExtra(const void* buf, uint32_t len) {
        if (!isOpen() || len > extra_) return false;
        f_.clear(); f_.seekp(kHeaderSize);
        f_.write(static_cast<const char*>(buf), len);
        return static_cast<bool>(f_);
    }

private:
    std::streamoff pos(uint32_t n) const {
        return static_cast<std::streamoff>(kHeaderSize) + extra_ +
               static_cast<std::streamoff>(n) * sizeof(T);
    }
    bool writeCount() {            // recordCount sits at byte 8 of the header
        f_.seekp(8);
        f_.write(reinterpret_cast<const char*>(&count_), sizeof count_);
        return static_cast<bool>(f_);
    }
    std::fstream f_;
    uint32_t count_ = 0, extra_ = 0;
    uint16_t version_ = 0, type_ = 0;
};
