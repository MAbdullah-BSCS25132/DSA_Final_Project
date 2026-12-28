#pragma once
#include <cctype>
#include <cstdint>
#include <cstring>
#include <mutex>
#include <string>

#include "KnowledgeEngine.h"
#include "core/Config.h"
#include "core/Rooms.h"
#include "ds/MergeSort.h"
#include "ds/Stack.h"
#include "ds/Vec.h"
#include "storage/BinaryFile.h"

struct DocRecord {
    uint32_t docId, roomId, ownerId;
    char     title[64];
    uint8_t  pad0[4];
    int64_t  uploadedAt;
    int64_t  deletedAt;
    uint32_t firstChunk, chunkCount;
    uint64_t fileHash;
    uint64_t sizeBytes;
};
static_assert(sizeof(DocRecord) == 120, "docs.bin record must be 120 bytes");

struct DocInfo {
    uint32_t docId = 0, roomId = 0, ownerId = 0;
    std::string title;
    int64_t uploadedAt = 0;
    uint32_t firstChunk = 0, chunkCount = 0;
    uint64_t sizeBytes = 0;
};

enum class DocSort { NAME, DATE, SIZE };

enum class DocStatus {
    OK, NO_ROOM, NOT_MEMBER, LOCKED, BAD_TITLE, BAD_TYPE, TOO_BIG,
    DUPLICATE, EMPTY, NOT_TEXT, NOT_FOUND, NOT_ALLOWED, NOTHING_TO_UNDO, IO_ERROR
};

class DocService {
public:
    void init(IKnowledgeEngine* engine, RoomService* rooms, Config* cfg) {
        engine_ = engine;
        rooms_ = rooms;
        cfg_ = cfg;
    }

    bool open(const std::string& path) {
        std::lock_guard<std::mutex> g(m_);
        docs_.clear();
        bin_ = Stack<uint32_t>();
        if (!file_.open(path, FileType::Docs)) return false;
        Vec<uint32_t> deleted;
        for (uint32_t i = 0; i < file_.count(); ++i) {
            DocRecord r{};
            if (!file_.read(i, r) || r.docId != i + 1) return false;
            docs_.push_back(r);
            if (r.deletedAt != 0) deleted.push_back(r.docId);
        }
        mergeSort(deleted, [this](uint32_t a, uint32_t b) {
            return docs_[a - 1].deletedAt < docs_[b - 1].deletedAt;
        });
        for (size_t i = 0; i < deleted.size(); ++i) bin_.push(deleted[i]);
        return true;
    }

    DocStatus upload(uint32_t roomId, uint32_t userId, const std::string& title,
                     const std::string& text, int64_t now, DocInfo& out) {
        RoomInfo room;
        if (!rooms_->getRoom(roomId, room)) return DocStatus::NO_ROOM;
        if (!rooms_->isMember(roomId, userId)) return DocStatus::NOT_MEMBER;
        if (room.locked || cfg_->getInt("read_only_lock") != 0) return DocStatus::LOCKED;
        if (!validTitle(title)) return DocStatus::BAD_TITLE;
        if (!hasTextExtension(title)) return DocStatus::BAD_TYPE;
        uint64_t maxBytes = static_cast<uint64_t>(cfg_->getInt("max_upload_kb", 512)) * 1024;
        if (text.size() > maxBytes) return DocStatus::TOO_BIG;

        uint32_t docId;
        {
            std::lock_guard<std::mutex> g(m_);
            if (!file_.isOpen()) return DocStatus::IO_ERROR;
            docId = static_cast<uint32_t>(docs_.size()) + 1;
        }
        IngestResult res = engine_->ingest(roomId, docId, title, text);
        if (res.status == IngestStatus::DUPLICATE) return DocStatus::DUPLICATE;
        if (res.status == IngestStatus::EMPTY) return DocStatus::EMPTY;
        if (res.status == IngestStatus::NOT_TEXT) return DocStatus::NOT_TEXT;

        DocRecord r{};
        r.docId = docId;
        r.roomId = roomId;
        r.ownerId = userId;
        std::memcpy(r.title, title.data(), title.size());
        r.uploadedAt = now;
        r.firstChunk = res.firstChunk;
        r.chunkCount = res.chunkCount;
        r.fileHash = fnv1a(text);
        r.sizeBytes = text.size();

        std::lock_guard<std::mutex> g(m_);
        if (file_.append(r) == 0xFFFFFFFFu) return DocStatus::IO_ERROR;
        file_.flush();
        docs_.push_back(r);
        out = toInfo(r);
        return DocStatus::OK;
    }

    DocStatus remove(uint32_t docId, uint32_t userId, bool isAdmin, int64_t now) {
        {
            std::lock_guard<std::mutex> g(m_);
            if (docId == 0 || docId > docs_.size() || docs_[docId - 1].deletedAt != 0)
                return DocStatus::NOT_FOUND;
            DocRecord& r = docs_[docId - 1];
            bool allowed = isAdmin || r.ownerId == userId;
            if (!allowed) {
                RoomInfo room;
                allowed = rooms_->getRoom(r.roomId, room) && room.ownerId == userId;
            }
            if (!allowed) return DocStatus::NOT_ALLOWED;
            r.deletedAt = now > 0 ? now : 1;
            if (!file_.write(docId - 1, r)) return DocStatus::IO_ERROR;
            file_.flush();
            bin_.push(docId);
        }
        engine_->setDocActive(docId, false);
        return DocStatus::OK;
    }

    // Deletes every document of a deleted room. They cannot be restored, so they do not go in the bin.
    DocStatus removeRoom(uint32_t roomId, int64_t now) {
        Vec<uint32_t> removed;
        {
            std::lock_guard<std::mutex> g(m_);
            for (size_t i = 0; i < docs_.size(); ++i) {
                DocRecord& r = docs_[i];
                if (r.roomId != roomId || r.deletedAt != 0) continue;
                r.deletedAt = now > 0 ? now : 1;
                if (!file_.write(static_cast<uint32_t>(i), r)) return DocStatus::IO_ERROR;
                removed.push_back(r.docId);
            }
            file_.flush();
        }
        for (size_t i = 0; i < removed.size(); ++i) engine_->setDocActive(removed[i], false);
        return DocStatus::OK;
    }

    DocStatus undoDelete(uint32_t userId, DocInfo& restored) {
        uint32_t docId = 0;
        {
            std::lock_guard<std::mutex> g(m_);
            Stack<uint32_t> skipped;
            while (!bin_.empty()) {
                uint32_t id = bin_.pop();
                RoomInfo room;
                if (!rooms_->getRoom(docs_[id - 1].roomId, room)) continue;   // its room was deleted
                if (docs_[id - 1].ownerId == userId) { docId = id; break; }
                skipped.push(id);
            }
            while (!skipped.empty()) bin_.push(skipped.pop());
            if (docId == 0) return DocStatus::NOTHING_TO_UNDO;
            DocRecord& r = docs_[docId - 1];
            r.deletedAt = 0;
            if (!file_.write(docId - 1, r)) return DocStatus::IO_ERROR;
            file_.flush();
            restored = toInfo(r);
        }
        engine_->setDocActive(docId, true);
        return DocStatus::OK;
    }

    bool getDoc(uint32_t docId, DocInfo& out) {
        std::lock_guard<std::mutex> g(m_);
        if (docId == 0 || docId > docs_.size() || docs_[docId - 1].deletedAt != 0) return false;
        out = toInfo(docs_[docId - 1]);
        return true;
    }
    bool findByChunk(uint32_t chunkId, DocInfo& out) {
        std::lock_guard<std::mutex> g(m_);
        for (size_t i = docs_.size(); i-- > 0;) {
            const DocRecord& r = docs_[i];
            if (r.deletedAt == 0 && chunkId >= r.firstChunk && chunkId - r.firstChunk < r.chunkCount) {
                out = toInfo(r);
                return true;
            }
        }
        return false;
    }

    Vec<DocInfo> list(uint32_t roomId, DocSort sort) {
        Vec<DocInfo> out;
        {
            std::lock_guard<std::mutex> g(m_);
            for (size_t i = 0; i < docs_.size(); ++i)
                if (docs_[i].roomId == roomId && docs_[i].deletedAt == 0)
                    out.push_back(toInfo(docs_[i]));
        }
        if (sort == DocSort::NAME)
            mergeSort(out, [](const DocInfo& a, const DocInfo& b) { return lower(a.title) < lower(b.title); });
        else if (sort == DocSort::DATE)
            mergeSort(out, [](const DocInfo& a, const DocInfo& b) { return a.uploadedAt > b.uploadedAt; });
        else
            mergeSort(out, [](const DocInfo& a, const DocInfo& b) { return a.sizeBytes > b.sizeBytes; });
        return out;
    }

private:
    static DocInfo toInfo(const DocRecord& r) {
        DocInfo i;
        i.docId = r.docId;
        i.roomId = r.roomId;
        i.ownerId = r.ownerId;
        i.title.assign(r.title, strnlen(r.title, sizeof r.title));
        i.uploadedAt = r.uploadedAt;
        i.firstChunk = r.firstChunk;
        i.chunkCount = r.chunkCount;
        i.sizeBytes = r.sizeBytes;
        return i;
    }
    static std::string lower(std::string s) {
        for (char& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        return s;
    }
    static bool validTitle(const std::string& t) {
        if (t.empty() || t.size() > 63) return false;
        for (char c : t) if (c < 32 || c > 126 || c == '/' || c == '\\') return false;
        return true;
    }
    static bool endsWith(const std::string& s, const std::string& ext) {
        return s.size() > ext.size() && lower(s.substr(s.size() - ext.size())) == ext;
    }
    static bool hasTextExtension(const std::string& t) {
        return endsWith(t, ".md") || endsWith(t, ".txt");
    }
    static uint64_t fnv1a(const std::string& s) {
        uint64_t h = 1469598103934665603ULL;
        for (unsigned char c : s) { h ^= c; h *= 1099511628211ULL; }
        return h;
    }

    std::mutex m_;
    IKnowledgeEngine* engine_ = nullptr;
    RoomService* rooms_ = nullptr;
    Config* cfg_ = nullptr;
    BinaryFile<DocRecord> file_;
    Vec<DocRecord> docs_;
    Stack<uint32_t> bin_;
};
