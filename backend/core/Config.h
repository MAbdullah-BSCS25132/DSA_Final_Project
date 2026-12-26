// Control-panel settings (Person 2), stored in config.bin (48-byte records: key, int value, real value).
// Every known setting has a default and an allowed range; missing keys are added on open().
// Thread-safe (one mutex). Changes are written to disk at once.
#pragma once
#include <cstdint>
#include <cstring>
#include <mutex>
#include <string>

#include "KnowledgeEngine.h"
#include "ds/HashMap.h"
#include "ds/Vec.h"
#include "storage/BinaryFile.h"

struct ConfigRecord {
    char    key[32];
    int64_t intValue;
    double  realValue;
};
static_assert(sizeof(ConfigRecord) == 48, "config.bin record must be 48 bytes");

class Config {
public:
    // Loads config.bin (creates it if missing) and adds any setting that is not in the file yet.
    bool open(const std::string& path) {
        std::lock_guard<std::mutex> g(m_);
        recs_.clear();
        index_ = HashMap<std::string, uint32_t>();
        if (!file_.open(path, FileType::Config)) return false;
        for (uint32_t i = 0; i < file_.count(); ++i) {
            ConfigRecord r{};
            if (!file_.read(i, r)) return false;
            r.key[sizeof r.key - 1] = '\0';
            recs_.push_back(r);
            index_.put(r.key, i);
        }
        for (const Def* d = defs(); d->key; ++d) {
            if (index_.find(d->key)) continue;
            ConfigRecord r{};
            std::strncpy(r.key, d->key, sizeof r.key - 1);
            if (d->isReal) r.realValue = d->def; else r.intValue = static_cast<int64_t>(d->def);
            uint32_t idx = file_.append(r);
            if (idx == 0xFFFFFFFFu) return false;
            recs_.push_back(r);
            index_.put(d->key, idx);
        }
        file_.flush();
        return true;
    }

    int64_t getInt(const std::string& key, int64_t fallback = 0) {
        std::lock_guard<std::mutex> g(m_);
        uint32_t* i = index_.find(key);
        return i ? recs_[*i].intValue : fallback;
    }
    double getReal(const std::string& key, double fallback = 0.0) {
        std::lock_guard<std::mutex> g(m_);
        uint32_t* i = index_.find(key);
        return i ? recs_[*i].realValue : fallback;
    }

    // false if the key is unknown, has the other kind (int vs real) or the value is out of range.
    bool setInt(const std::string& key, int64_t v) {
        const Def* d = find(key);
        if (!d || d->isReal || v < d->lo || v > d->hi) return false;
        std::lock_guard<std::mutex> g(m_);
        uint32_t i = *index_.find(key);
        recs_[i].intValue = v;
        return file_.write(i, recs_[i]) && (file_.flush(), true);
    }
    bool setReal(const std::string& key, double v) {
        const Def* d = find(key);
        if (!d || !d->isReal || v < d->lo || v > d->hi) return false;
        std::lock_guard<std::mutex> g(m_);
        uint32_t i = *index_.find(key);
        recs_[i].realValue = v;
        return file_.write(i, recs_[i]) && (file_.flush(), true);
    }

    // llm_provider is stored as a number: 0 python_bridge, 1 class_api, 2 local_fallback.
    static const char* providerName(int64_t code) {
        switch (code) {
            case 1: return "class_api";
            case 2: return "local_fallback";
            default: return "python_bridge";
        }
    }

    // Settings handed to the engine (IKnowledgeEngine::applyConfig).
    // llm_endpoint keeps the EngineConfig default: the 48-byte record has no room for a string.
    EngineConfig toEngineConfig() {
        EngineConfig c;
        c.chunkWords = static_cast<int>(getInt("chunk_words", c.chunkWords));
        c.chunkOverlap = static_cast<int>(getInt("chunk_overlap", c.chunkOverlap));
        c.topK = static_cast<int>(getInt("top_k", c.topK));
        c.contextTokens = static_cast<int>(getInt("context_tokens", c.contextTokens));
        c.hybridAlpha = static_cast<float>(getReal("hybrid_alpha", c.hybridAlpha));
        c.beta = static_cast<float>(getReal("mastery_beta", c.beta));
        c.llmProvider = providerName(getInt("llm_provider", 0));
        return c;
    }

private:
    struct Def { const char* key; bool isReal; double def, lo, hi; };
    static const Def* defs() {
        static const Def table[] = {
            {"ask_limit_x",      false, 20,   1,   1000},
            {"ask_window_y_min", false, 60,   1,   1440},
            {"llm_provider",     false, 0,    0,   2},
            {"chunk_words",      false, 200,  20,  2000},
            {"chunk_overlap",    false, 30,   0,   500},
            {"top_k",            false, 4,    1,   20},
            {"hybrid_alpha",     true,  0.6,  0,   1},
            {"mastery_beta",     true,  0.3,  0,   1},
            {"context_tokens",   false, 1024, 128, 8192},
            {"quiz_size",        false, 5,    1,   20},
            {"max_upload_kb",    false, 512,  1,   10240},
            {"read_only_lock",   false, 0,    0,   1},
            {nullptr, false, 0, 0, 0}};
        return table;
    }
    static const Def* find(const std::string& key) {
        for (const Def* d = defs(); d->key; ++d) if (key == d->key) return d;
        return nullptr;
    }

    std::mutex m_;
    BinaryFile<ConfigRecord> file_;
    Vec<ConfigRecord> recs_;
    HashMap<std::string, uint32_t> index_;    // key -> record index
};
