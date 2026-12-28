// The real engine: puts notes, answers, quizzes and performance behind KnowledgeEngine.h,
// so the server can use them for many students and course rooms.
#include "KnowledgeEngine.h"

#include <algorithm>
#include <cstdio>
#include <filesystem>
#include <iostream>
#include <map>
#include <memory>
#include <mutex>
#include <queue>
#include <sstream>
#include <set>
#include <string>
#include <unordered_map>
#include <vector>
#include "ai/LanguageModel.h"
#include "quiz/QuizMaker.h"
#include "rag/AnswerEngine.h"
#include "rag/Chunker.h"
#include "rag/SearchIndex.h"
#include "rag/TopicGraph.h"
#include "storage/Storage.h"
using namespace std;

namespace {

struct Document {
    uint32_t docId, roomId;
    bool active;  // false after a delete, so it can be undone
    string title;
    uint32_t firstChunk, chunkCount;
};

struct StoredChunk {
    uint32_t docIndex;
    string text;
};

struct Topic {
    uint32_t roomId;
    string name;
};

struct TopicStat {
    float ema = 0.5f;  // 0 = weak, 1 = strong
    uint32_t attempts = 0, correct = 0;
    int64_t lastSeen = 0;
};

struct Room {
    vector<Chunk> chunks;        // active chunks only
    vector<uint32_t> chunkIds;   // position in chunks -> chunkId in the whole engine
    vector<uint32_t> topicIds;   // position in chunks -> main topic
    set<uint32_t> allTopics, quizTopics;
    SearchIndex index;
    QuizMaker maker;
    TopicGraph graph;
    vector<set<string>> chunkTopics;  // position in chunks -> names of its topics

    Room(const vector<Chunk>& c, const vector<uint32_t>& ids) : chunks(c), chunkIds(ids), maker(c) {
        index.build(chunks);
        graph.build(maker.topicSentences(), maker.topicList(), chunks);
        chunkTopics.resize(chunks.size());
        for (auto& entry : maker.topicList()) chunkTopics[entry.first].insert(entry.second);
    }
};

template <class T> void writeValue(ostream& out, const T& value) {
    out.write((const char*)&value, sizeof(value));
}
template <class T> bool readValue(istream& in, T& value) {
    return (bool)in.read((char*)&value, sizeof(value));
}

string toLower(string s) {
    for (char& c : s) c = (char)tolower((unsigned char)c);
    return s;
}

// The words that matter in a text. "stacks" and "stack" count as the same word.
set<string> keyWords(const string& text) {
    set<string> words;
    for (string word : tokenize(text)) {
        if (isStopWord(word)) continue;
        if (word.size() > 3 && word.back() == 's') word.pop_back();
        words.insert(word);
    }
    return words;
}

struct Passage {
    string text;
    int score = -1;
};

// Finds the sentence of a chunk that shares the most words with the question and the answer.
// Words from the question count double.
Passage bestPassage(const string& chunk, const set<string>& question, const set<string>& answer) {
    const int maxWords = 40;  // notes without full stops are cut here
    if (chunk.empty()) return Passage();
    vector<string> sentences(1);
    int count = 0;
    istringstream in(chunk);
    for (string word; in >> word;) {
        if (count > 0) sentences.back() += ' ';
        sentences.back() += word;
        char last = word.back();
        if (last == '.' || last == '!' || last == '?' || ++count == maxWords) {
            sentences.push_back("");
            count = 0;
        }
    }
    if (sentences.back().empty() && sentences.size() > 1) sentences.pop_back();

    Passage best;
    for (size_t i = 0; i < sentences.size(); i++) {
        Passage p;
        p.text = sentences[i];
        p.score = 0;
        for (const string& word : keyWords(p.text))
            p.score += 2 * (int)question.count(word) + (int)answer.count(word);
        // A chunk can start or end in the middle of a sentence, so prefer a whole sentence.
        bool cutStart = i == 0 && islower((unsigned char)p.text[0]);
        bool cutEnd = i + 1 == sentences.size() && isalnum((unsigned char)p.text.back());
        if ((cutStart || cutEnd) && p.score > 0) p.score--;
        if (p.score > best.score) best = p;
    }
    return best;
}

class Engine : public IKnowledgeEngine {
    mutex m;  // the server may call from several threads
    string folder = "data";
    EngineConfig config;
    shared_ptr<LanguageModel> model = make_shared<PythonModel>();

    vector<Document> docs;
    vector<StoredChunk> chunks;                    // chunkId = position
    vector<Topic> topicTable;                      // topicId = position + 1
    map<pair<uint32_t, string>, uint32_t> topicIds;  // (room, topic name) -> topicId
    map<pair<uint32_t, uint32_t>, TopicStat> stats;  // (user, topicId) -> performance
    unordered_map<uint32_t, shared_ptr<Room>> rooms;

    // ---------- Files ----------
    string file(const string& name) const { return (filesystem::path(folder) / name).string(); }

    // Writes a new file first, so a crash cannot damage the old one.
    template <class Writer> void saveFile(const string& name, Writer write) {
        string path = file(name), temp = path + ".tmp";
        ofstream out(temp, ios::binary);
        write(out);
        out.close();
        if (out.fail() || rename(temp.c_str(), path.c_str()) != 0)
            cerr << "Could not save " << path << "\n";
    }
    // Notes are compressed: "HUF1", then the Huffman data.
    void saveDocs() {
        ostringstream plain;
        writeValue(plain, (uint32_t)docs.size());
        for (const Document& d : docs) {
            writeValue(plain, d.docId);
            writeValue(plain, d.roomId);
            writeValue(plain, (uint8_t)d.active);
            writeString(plain, d.title);
            writeValue(plain, d.chunkCount);
            for (uint32_t i = 0; i < d.chunkCount; i++)
                writeString(plain, chunks[d.firstChunk + i].text);
        }
        saveFile("engine_docs.bin", [&](ofstream& out) {
            out << "HUF1" << Huffman::compress(plain.str());
        });
    }

    void saveTopics() {
        saveFile("engine_topics.bin", [&](ofstream& out) {
            writeValue(out, (uint32_t)topicTable.size());
            for (const Topic& t : topicTable) {
                writeValue(out, t.roomId);
                writeString(out, t.name);
            }
        });
    }

    void saveStats() {
        saveFile("engine_mastery.bin", [&](ofstream& out) {
            writeValue(out, (uint32_t)stats.size());
            for (auto& entry : stats) {
                writeValue(out, entry.first.first);
                writeValue(out, entry.first.second);
                writeValue(out, entry.second.ema);
                writeValue(out, entry.second.attempts);
                writeValue(out, entry.second.correct);
                writeValue(out, entry.second.lastSeen);
            }
        });
    }

    // The load functions return false only if a file exists but is damaged.
    bool loadDocs() {
        
        ifstream saved(file("engine_docs.bin"), ios::binary);
        if (!saved) return true;
        stringstream buffer;
        buffer << saved.rdbuf();
        string data = buffer.str();
        if (data.compare(0, 4, "HUF1") == 0) {  // older files are not compressed
            string plain;
            if (!Huffman::decompress(data.substr(4), plain)) return false;
            data = plain;
        }

        istringstream in(data);
        uint32_t count = 0;
        if (!readValue(in, count)) return false;
        for (uint32_t i = 0; i < count; i++) {
            Document d{};
            uint8_t active = 0;
            if (!readValue(in, d.docId) || !readValue(in, d.roomId) || !readValue(in, active) ||
                !readString(in, d.title) || !readValue(in, d.chunkCount)) return false;
            d.active = active != 0;
            d.firstChunk = (uint32_t)chunks.size();
            for (uint32_t j = 0; j < d.chunkCount; j++) {
                string text;
                if (!readString(in, text)) return false;
                chunks.push_back({i, text});
            }
            docs.push_back(d);
        }
        return true;
    }

    bool loadTopics() {
        ifstream in(file("engine_topics.bin"), ios::binary);
        if (!in) return true;
        uint32_t count = 0;
        if (!readValue(in, count)) return false;
        for (uint32_t i = 0; i < count; i++) {
            Topic t{};
            if (!readValue(in, t.roomId) || !readString(in, t.name)) return false;
            topicTable.push_back(t);
            topicIds[{t.roomId, toLower(t.name)}] = i + 1;
        }
        return true;
    }

    bool loadStats() {
        ifstream in(file("engine_mastery.bin"), ios::binary);
        if (!in) return true;
        uint32_t count = 0;
        if (!readValue(in, count)) return false;
        for (uint32_t i = 0; i < count; i++) {
            uint32_t userId = 0, topicId = 0;
            TopicStat s;
            if (!readValue(in, userId) || !readValue(in, topicId) || !readValue(in, s.ema) ||
                !readValue(in, s.attempts) || !readValue(in, s.correct) ||
                !readValue(in, s.lastSeen)) return false;
            stats[{userId, topicId}] = s;
        }
        return true;
    }

    // ---------- Helpers ----------
    uint32_t topicIdFor(uint32_t roomId, const string& name) {
        uint32_t& id = topicIds[{roomId, toLower(name)}];
        if (id == 0) {
            topicTable.push_back({roomId, name});
            id = (uint32_t)topicTable.size();
        }
        return id;
    }

    void buildRoom(uint32_t roomId) {
        vector<Chunk> active;
        vector<uint32_t> ids;
        for (const Document& d : docs) {
            if (d.roomId != roomId || !d.active) continue;
            for (uint32_t i = 0; i < d.chunkCount; i++) {
                active.push_back({d.title, chunks[d.firstChunk + i].text});
                ids.push_back(d.firstChunk + i);
            }
        }
        auto room = make_shared<Room>(active, ids);

        // A chunk's main topic is the one with the most questions in it.
        vector<map<uint32_t, int>> counts(active.size());
        for (auto& entry : room->maker.topicList()) {
            uint32_t id = topicIdFor(roomId, entry.second);
            room->quizTopics.insert(id);
            counts[entry.first][id]++;
        }
        room->allTopics = room->quizTopics;
        for (size_t i = 0; i < active.size(); i++) {
            uint32_t best = 0;
            for (auto& c : counts[i])
                if (best == 0 || c.second > counts[i][best]) best = c.first;
            if (best == 0) best = topicIdFor(roomId, active[i].title);
            room->topicIds.push_back(best);
            room->allTopics.insert(best);
        }
        rooms[roomId] = room;
    }

    // Returns nullptr if the room has no notes. Answers keep using the room they started
    // with, so notes can change while the model is still writing.
    shared_ptr<Room> findRoom(uint32_t roomId) {
        auto it = rooms.find(roomId);
        return it == rooms.end() ? nullptr : it->second;
    }

    Source makeSource(const Room& room, int position, double score) const {
        uint32_t chunkId = room.chunkIds[position];
        uint32_t topicId = room.topicIds[position];
        return Source{docs[chunks[chunkId].docIndex].docId, chunkId, topicId,
                      topicTable[topicId - 1].name, room.chunks[position].text.substr(0, 160),
                      (float)score};
    }

    TopicStat statFor(uint32_t userId, uint32_t topicId) const {
        auto it = stats.find({userId, topicId});
        return it == stats.end() ? TopicStat() : it->second;
    }

public:
    bool open(const string& dataDir) override {
        lock_guard<mutex> lock(m);
        folder = dataDir;
        docs.clear();
        chunks.clear();
        topicTable.clear();
        topicIds.clear();
        stats.clear();
        rooms.clear();

        error_code error;
        filesystem::create_directories(folder, error);
        if (!filesystem::is_directory(folder, error)) return false;
        if (!loadDocs() || !loadTopics() || !loadStats()) return false;

        set<uint32_t> roomIds;
        for (const Document& d : docs) roomIds.insert(d.roomId);
        for (uint32_t id : roomIds) buildRoom(id);
        return true;
    }

    void applyConfig(const EngineConfig& c) override {
        lock_guard<mutex> lock(m);
        config = c;
        // "http://127.0.0.1:9000" -> 9000
        int port = atoi(c.llmEndpoint.substr(c.llmEndpoint.find_last_of(':') + 1).c_str());
        model = make_shared<PythonModel>(port > 0 ? port : 9000);
    }

    // ---------- Notes ----------
    IngestResult ingest(uint32_t roomId, uint32_t docId, const string& title,
                        const string& text) override {
        lock_guard<mutex> lock(m);
        IngestResult result{};
        if (text.find('\0') != string::npos) {
            result.status = IngestStatus::NOT_TEXT;
            return result;
        }
        vector<Chunk> added = ::chunkText(title, text, config.chunkWords, config.chunkOverlap);
        if (added.empty()) {
            result.status = IngestStatus::EMPTY;
            return result;
        }
        for (const Document& d : docs) {
            bool sameNotes = d.roomId == roomId && d.active &&
                             (d.title == title || (d.chunkCount == added.size() &&
                                                   chunks[d.firstChunk].text == added[0].text));
            if (d.docId == docId || sameNotes) {
                result.status = IngestStatus::DUPLICATE;
                return result;
            }
        }

        result.status = IngestStatus::OK;
        result.firstChunk = (uint32_t)chunks.size();
        result.chunkCount = (uint32_t)added.size();
        docs.push_back({docId, roomId, true, title, result.firstChunk, result.chunkCount});
        for (const Chunk& c : added) chunks.push_back({(uint32_t)docs.size() - 1, c.text});
        buildRoom(roomId);

        const Room& room = *rooms[roomId];
        set<uint32_t> docTopics;
        for (auto& entry : room.maker.topicList())
            if (room.chunkIds[entry.first] >= result.firstChunk)
                docTopics.insert(topicIdFor(roomId, entry.second));
        result.topicCount = max<uint32_t>(1, (uint32_t)docTopics.size());
        saveDocs();
        saveTopics();
        return result;
    }

    void setDocActive(uint32_t docId, bool active) override {
        lock_guard<mutex> lock(m);
        for (Document& d : docs) {
            if (d.docId != docId || d.active == active) continue;
            d.active = active;
            buildRoom(d.roomId);
            saveDocs();
            saveTopics();
            return;
        }
    }

    void reembedAll() override {}  // search uses words, so there are no embeddings to rebuild

    string chunkText(uint32_t chunkId) override {
        lock_guard<mutex> lock(m);
        return chunkId < chunks.size() ? chunks[chunkId].text : "";
    }

        // Scores the other chunks by shared words (search) and by connected topics (graph).
    // Each part gives up to 1 point.
    Vec<struct Source> related(uint32_t chunkId, int maxN) override {
        lock_guard<mutex> lock(m);
        Vec<struct Source> list;
        if (chunkId >= chunks.size() || maxN <= 0) return list;
        shared_ptr<Room> room = findRoom(docs[chunks[chunkId].docIndex].roomId);
        int count = (int)room->chunks.size();
        vector<double> words(count, 0), links(count, 0);
        for (const SearchResult& r : room->index.search(chunks[chunkId].text, count))
            words[r.chunkId] = r.score;

        int self = -1;  // stays -1 if this chunk's notes are deleted
        for (int i = 0; i < count; i++)
            if (room->chunkIds[i] == chunkId) self = i;
        if (self != -1) {
            words[self] = 0;
            unordered_map<string, int> steps = room->graph.nearby(room->chunkTopics[self]);
            for (int i = 0; i < count; i++) {
                if (i == self) continue;
                for (const string& topic : room->chunkTopics[i])
                    if (steps.count(topic)) links[i] += 1.0 / (1 + steps[topic]);  // closer = more
            }
        }

        double mostWords = 0, mostLinks = 0;
        for (int i = 0; i < count; i++) {
            mostWords = max(mostWords, words[i]);
            mostLinks = max(mostLinks, links[i]);
        }
        priority_queue<pair<double, int>> best;
        for (int i = 0; i < count; i++) {
            double score = (mostWords > 0 ? words[i] / mostWords : 0) +
                           (mostLinks > 0 ? links[i] / mostLinks : 0);
            if (score > 0) best.push({score, -i});
        }
        while (!best.empty() && (int)list.size() < maxN) {
            list.push_back(makeSource(*room, -best.top().second, best.top().first));
            best.pop();
        }
        return list;
    }

    // ---------- Performance ----------
    Vec<TopicInfo> topics(uint32_t roomId) override {
        lock_guard<mutex> lock(m);
        Vec<TopicInfo> list;
        shared_ptr<Room> room = findRoom(roomId);
        if (!room) return list;
        for (uint32_t id : room->allTopics) list.push_back({id, 0, topicTable[id - 1].name});
        return list;
    }

    void recordResults(uint32_t userId, uint32_t roomId, const Vec<AnswerResult>& results,
                       int64_t now) override {
        lock_guard<mutex> lock(m);
        for (const AnswerResult& r : results) {
            bool known = r.topicId >= 1 && r.topicId <= topicTable.size() &&
                         topicTable[r.topicId - 1].roomId == roomId;
            if (!known) continue;
            TopicStat& s = stats[{userId, r.topicId}];
            s.ema = (1 - config.beta) * s.ema + config.beta * (r.correct ? 1.0f : 0.0f);
            s.attempts++;
            if (r.correct) s.correct++;
            s.lastSeen = now;
        }
        saveStats();
    }

    Vec<TopicMastery> mastery(uint32_t userId, uint32_t roomId) override {
        lock_guard<mutex> lock(m);
        Vec<TopicMastery> list;
        shared_ptr<Room> room = findRoom(roomId);
        if (!room) return list;
        for (uint32_t id : room->allTopics) {
            TopicStat s = statFor(userId, id);
            list.push_back({id, topicTable[id - 1].name, s.ema, s.attempts, s.correct, s.lastSeen});
        }
        return list;
    }

    // Weakest topics first.
    Vec<uint32_t> pickQuizTopics(uint32_t userId, uint32_t roomId, int n) override {
        lock_guard<mutex> lock(m);
        Vec<uint32_t> picked;
        shared_ptr<Room> room = findRoom(roomId);
        if (!room) return picked;
        vector<pair<float, uint32_t>> order;
        for (uint32_t id : room->quizTopics) order.push_back({statFor(userId, id).ema, id});
        sort(order.begin(), order.end());
        for (size_t i = 0; i < order.size() && (int)i < n; i++) picked.push_back(order[i].second);
        return picked;
    }

    // ---------- Answers and quizzes ----------
    Answer ask(uint32_t roomId, const string& question) override {
        shared_ptr<Room> room;
        shared_ptr<LanguageModel> currentModel;
        int topK;
        {
            lock_guard<mutex> lock(m);
            room = findRoom(roomId);
            currentModel = model;
            topK = max(1, min(config.topK, 2));  // a small model gets confused by more text
        }
        Answer answer{};
        if (!room) {
            answer.text = "This room has no notes yet.";
            return answer;
        }

        // The model is slow, so other calls must not wait for it.
        RagAnswer result = AnswerEngine(room->chunks, room->index, *currentModel).ask(question, topK);
        answer.text = result.text;
        answer.usedModel = !result.sources.empty();
        if (!answer.usedModel) return answer;

        // Show the sentence that supports the answer, best match first.
        lock_guard<mutex> lock(m);
        set<string> questionWords = keyWords(question), answerWords = keyWords(answer.text);
        vector<pair<int, Source>> found;
        for (const SearchResult& r : room->index.search(question, topK)) {
            Passage p = bestPassage(room->chunks[r.chunkId].text, questionWords, answerWords);
            Source source = makeSource(*room, r.chunkId, r.score);
            source.snippet = p.text;
            found.push_back({p.score, source});
        }
        stable_sort(found.begin(), found.end(),
                    [](const auto& a, const auto& b) { return a.first > b.first; });
        for (const auto& f : found) {
            // Skip a chunk that only mentions the topic, or repeats a sentence (chunks overlap).
            bool skip = !answer.sources.empty() && f.first * 2 <= found[0].first;
            for (const Source& s : answer.sources)
                skip = skip || s.snippet.find(f.second.snippet) != string::npos;
            if (!skip) answer.sources.push_back(f.second);
        }
        return answer;
    }

    // No topicIds means a quiz on everything. May return fewer than count questions.
    Vec<Question> buildQuiz(uint32_t roomId, const Vec<uint32_t>& wantedTopics, int count) override {
        lock_guard<mutex> lock(m);
        Vec<Question> quiz;
        shared_ptr<Room> room = findRoom(roomId);
        if (!room || count <= 0) return quiz;

        map<uint32_t, vector<Question>> byTopic;
        vector<Question> all;
        for (const QuizItem& item : room->maker.makeQuiz(1000000)) {
            Question q{};
            bool fits = item.text.size() < sizeof(q.stem);
            for (const string& option : item.options) fits = fits && option.size() < sizeof(q.options[0]);
            if (!fits) continue;
            q.chunkId = room->chunkIds[item.chunkId];
            q.topicId = topicIdFor(roomId, item.topic);
            snprintf(q.stem, sizeof(q.stem), "%s", item.text.c_str());
            for (int i = 0; i < 4; i++)
                snprintf(q.options[i], sizeof(q.options[i]), "%s", item.options[i].c_str());
            q.correct = (uint8_t)item.correct;
            q.origin = 1;  // 0 = written by the model, 1 = made from the notes
            byTopic[q.topicId].push_back(q);
            all.push_back(q);
        }

        if (wantedTopics.empty()) {
            for (size_t i = 0; i < all.size() && (int)i < count; i++) quiz.push_back(all[i]);
            return quiz;
        }
        // Take one question from each topic in turn, so every topic gets a share.
        set<uint32_t> used;
        vector<uint32_t> order;
        for (uint32_t id : wantedTopics)
            if (used.insert(id).second) order.push_back(id);
        for (size_t round = 0; round < all.size(); round++)
            for (uint32_t id : order)
                if (round < byTopic[id].size() && (int)quiz.size() < count)
                    quiz.push_back(byTopic[id][round]);
        return quiz;
    }
};

}  // namespace

IKnowledgeEngine* makeEngine() { return new Engine(); }