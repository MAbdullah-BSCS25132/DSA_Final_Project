
#include "http/Api.h"
#include <cstring>
#include <ctime>
#include <exception>
#include <functional>
#include <future>
#include <map>
#include <memory>
#include <string>

#include "http/Json.h"

namespace {

int64_t nowSec() { return static_cast<int64_t>(std::time(nullptr)); }

void sendJson(httplib::Response& res, int status, const Json& j) {
    res.status = status;
    res.set_content(j.dump(), "application/json");
}

void sendError(httplib::Response& res, int status, const std::string& code, const std::string& message) {
    Json j = Json::object();
    j.set("error", code).set("message", message);
    sendJson(res, status, j);
}

void sendBusy(httplib::Response& res) {
    res.set_header("Retry-After", "1");
    sendError(res, 503, "busy", "server is busy, retry in a moment");
}

void sendRateLimited(httplib::Response& res, int64_t retryAfter) {
    res.set_header("Retry-After", std::to_string(retryAfter));
    sendError(res, 429, "rate_limited", "question limit reached");
}

bool parseBody(const httplib::Request& req, httplib::Response& res, Json& body) {
    if (!Json::parse(req.body, body) || !body.isObject()) {
        sendError(res, 400, "bad_json", "request body must be a JSON object");
        return false;
    }
    return true;
}

std::string bearerToken(const httplib::Request& req) {
    const std::string prefix = "Bearer ";
    std::string h = req.get_header_value("Authorization");
    if (h.compare(0, prefix.size(), prefix) != 0) return std::string();
    return h.substr(prefix.size());
}

bool requireAuth(AppContext& app, const httplib::Request& req, httplib::Response& res, uint32_t& userId) {
    std::string token = bearerToken(req);
    if (token.empty() || !app.auth.validate(token, userId)) {
        sendError(res, 401, "unauthorized", "missing or invalid token");
        return false;
    }
    return true;
}

bool parseNumber(const std::string& s, uint32_t& out) {
    if (s.empty() || s.size() > 9) return false;
    uint32_t v = 0;
    for (char c : s) {
        if (c < '0' || c > '9') return false;
        v = v * 10 + static_cast<uint32_t>(c - '0');
    }
    out = v;
    return true;
}

bool parseId(const std::string& s, uint32_t& id) {
    return parseNumber(s, id) && id != 0;
}

template <class R>
bool onWorker(JobWorker& w, std::function<R()> f, R& out) {
    auto p = std::make_shared<std::promise<R>>();
    std::future<R> fut = p->get_future();

    bool queued = w.submit([p, f]() {
        try {
            p->set_value(f());
        } catch (...) {
            p->set_exception(std::current_exception());
        }
    });

    if (!queued) return false;
    out = fut.get();
    return true;
}

template <class R>
bool onWriter(AppContext& app, std::function<R()> f, R& out) {
    return onWorker<R>(app.writer, f, out);
}

struct SignupResult { AuthStatus status; uint32_t userId; };
struct CreateRoomResult { RoomStatus status; uint32_t roomId; std::string code; };
struct StatusResult { RoomStatus status; };
struct DocResult { DocStatus status; DocInfo info; };
struct QuizCreateResult {
    QuizStatus status;
    uint32_t quizId;
};

struct SubmitResult {
    QuizStatus status;
    QuizGrade grade;
    int32_t points = 0;
};

Json roomJson(const RoomInfo& r, bool isMember) {
    Json j = Json::object();
    j.set("roomId", r.roomId).set("name", r.name).set("ownerId", r.ownerId)
     .set("createdAt", r.createdAt).set("locked", r.locked)
     .set("memberCount", r.memberCount).set("member", isMember);
    return j;
}

bool isAdminUser(AppContext& app, uint32_t userId) {
    std::string name;
    uint8_t role = 0;
    return app.auth.getUser(userId, name, role) && role == 1;
}

Json docJson(AppContext& app, const DocInfo& d) {
    std::string owner;
    uint8_t role = 0;
    app.auth.getUser(d.ownerId, owner, role);
    Json j = Json::object();
    j.set("docId", d.docId).set("title", d.title).set("ownerId", d.ownerId).set("owner", owner)
     .set("uploadedAt", d.uploadedAt).set("sizeBytes", d.sizeBytes).set("chunkCount", d.chunkCount);
    return j;
}

void sendDocError(httplib::Response& res, DocStatus st) {
    switch (st) {
        case DocStatus::NO_ROOM:
        case DocStatus::NOT_FOUND: sendError(res, 404, "not_found", "no such room or document"); break;
        case DocStatus::NOT_MEMBER: sendError(res, 403, "not_member", "join the room first"); break;
        case DocStatus::NOT_ALLOWED: sendError(res, 403, "not_allowed", "you cannot change this document"); break;
        case DocStatus::LOCKED: sendError(res, 423, "locked", "uploads are locked right now"); break;
        case DocStatus::BAD_TITLE: sendError(res, 400, "bad_title", "title: 1-63 characters, no slashes"); break;
        case DocStatus::BAD_TYPE: sendError(res, 415, "bad_type", "only .txt and .md files are accepted"); break;
        case DocStatus::TOO_BIG: sendError(res, 413, "too_big", "the file is larger than the upload limit"); break;
        case DocStatus::DUPLICATE: sendError(res, 409, "duplicate", "this material was already uploaded"); break;
        case DocStatus::EMPTY: sendError(res, 400, "empty", "the file has no text"); break;
        case DocStatus::NOT_TEXT: sendError(res, 415, "not_text", "the file is not plain text"); break;
        case DocStatus::NOTHING_TO_UNDO: sendError(res, 404, "nothing_to_undo", "no deleted document to restore"); break;
        default: sendError(res, 500, "io_error", "could not save the change"); break;
    }
}

std::string fixedString(const char* s, size_t n) {
    return std::string(s, strnlen(s, n));
}

Json sourceJson(AppContext& app, const Source& s) {
    DocInfo d;
    std::string title;
    if (app.docs.getDoc(s.docId, d)) title = d.title;

    Json j = Json::object();
    j.set("docId", s.docId).set("chunkId", s.chunkId)
     .set("topicId", s.topicId).set("topicPath", s.topicPath)
     .set("title", title).set("snippet", s.snippet)
     .set("score", s.score);
    return j;
}

Json answerJson(AppContext& app, const Answer& answer) {
    Json sources = Json::array();

    for (size_t i = 0; i < answer.sources.size(); ++i) {
        sources.push(sourceJson(app, answer.sources[i]));
    }

    Json j = Json::object();
    j.set("answer", answer.text)
     .set("usedModel", answer.usedModel)
     .set("sources", sources);

    return j;
}

Json questionJson(const Question& q) {
    Json options = Json::array();

    for (int i = 0; i < 4; ++i) {
        options.push(fixedString(q.options[i], sizeof q.options[i]));
    }

    Json j = Json::object();
    j.set("chunkId", q.chunkId)
     .set("topicId", q.topicId)
     .set("stem", fixedString(q.stem, sizeof q.stem))
     .set("options", options);

    return j;
}

Json limitJson(AppContext& app, uint32_t userId, int64_t now) {
    int total = static_cast<int>(app.config.getInt("ask_limit_x", 20));
    int windowMin = static_cast<int>(app.config.getInt("ask_window_y_min", 60));
    int64_t windowSec = static_cast<int64_t>(windowMin) * 60;

    int left = app.limiter.remaining(userId, now, total, windowSec);
    int64_t resetsIn = app.limiter.retryAfter(userId, now, windowSec);

    Json j = Json::object();
    j.set("total", total)
     .set("left", left)
     .set("resetsIn", resetsIn);

    return j;
}

void sendQuizError(httplib::Response& res, QuizStatus st) {
    switch (st) {
        case QuizStatus::NOT_FOUND:
            sendError(res, 404, "not_found", "quiz not found");
            break;
        case QuizStatus::NOT_OWNER:
            sendError(res, 403, "not_owner", "this quiz belongs to another user");
            break;
        case QuizStatus::ALREADY_SUBMITTED:
            sendError(res, 409, "already_submitted", "quiz was already submitted");
            break;
        case QuizStatus::BAD_INPUT:
            sendError(res, 400, "bad_input", "quiz input is invalid");
            break;
        case QuizStatus::BAD_ANSWERS:
            sendError(res, 400, "bad_answers", "answers are invalid");
            break;
        default:
            sendError(res, 500, "io_error", "could not save quiz");
            break;
    }
}

bool requireRoomMember(
    AppContext& app,
    const httplib::Request& req,
    httplib::Response& res,
    uint32_t userId,
    uint32_t& roomId
) {
    RoomInfo room;

    if (!parseId(req.matches[1], roomId) ||
        !app.rooms.getRoom(roomId, room)) {
        sendError(res, 404, "not_found", "no such room");
        return false;
    }

    if (!app.rooms.isMember(roomId, userId)) {
        sendError(res, 403, "not_member", "join the room first");
        return false;
    }

    return true;
}

bool requireEngine(AppContext& app, httplib::Response& res) {
    if (app.engine) return true;
    sendError(res, 503, "no_engine", "the knowledge engine is not running");
    return false;
}


bool parseInt64(const std::string& s, int64_t& out) {
    if (s.empty() || s.size() > 18) return false;
    int64_t v = 0;
    for (char c : s) {
        if (c < '0' || c > '9') return false;
        v = v * 10 + (c - '0');
    }
    out = v;
    return true;
}

const char* eventName(uint8_t type) {
    switch (type) {
        case EV_UPLOAD:   return "upload";
        case EV_QUESTION: return "question";
        case EV_QUIZ:     return "quiz";
        case EV_DELETE:   return "delete";
        case EV_RESTORE:  return "restore";
        default:          return "other";
    }
}

const char* masteryLabel(float ema) {
    if (ema >= 0.7f) return "strong";
    if (ema >= 0.4f) return "learning";
    return "weak";
}

Json eventJson(AppContext& app, const EventInfo& e) {
    std::string name;
    uint8_t role = 0;
    app.auth.getUser(e.userId, name, role);

    Json j = Json::object();
    j.set("seq", e.seq)
     .set("ts", e.ts)
     .set("type", eventName(e.type))
     .set("userId", e.userId)
     .set("user", name)
     .set("roomId", e.roomId)
     .set("refId", e.refId)
     .set("value", e.value)
     .set("detail", e.detail);
    return j;
}

}  // namespace

void registerRoutes(httplib::Server& svr, AppContext& app) {
    svr.set_default_headers({
        {"Access-Control-Allow-Origin", "*"},
        {"Access-Control-Allow-Headers", "Authorization, Content-Type"},
        {"Access-Control-Allow-Methods", "GET, POST, PUT, DELETE, OPTIONS"}});
    svr.set_payload_max_length(12 * 1024 * 1024);

    svr.Options(R"(.*)", [](const httplib::Request&, httplib::Response& res) { res.status = 204; });

    svr.Post("/auth/signup", [&app](const httplib::Request& req, httplib::Response& res) {
        Json body;
        if (!parseBody(req, res, body)) return;
        std::string user = body.getString("username");
        std::string pass = body.getString("password");
        SignupResult r{};
        bool queued = onWriter<SignupResult>(app, [&app, user, pass]() {
            SignupResult x{};
            x.status = app.auth.signup(user, pass, nowSec(), x.userId);
            return x;
        }, r);
        if (!queued) return sendBusy(res);
        if (r.status == AuthStatus::OK) {
            Json j = Json::object();
            j.set("userId", r.userId);
            return sendJson(res, 201, j);
        }
        if (r.status == AuthStatus::USERNAME_TAKEN)
            return sendError(res, 409, "username_taken", "that username already exists");
        if (r.status == AuthStatus::BAD_INPUT)
            return sendError(res, 400, "bad_input",
                             "username: 3-31 letters, digits, _ . - ; password: 6-128 characters");
        sendError(res, 500, "io_error", "could not save the account");
    });

    svr.Post("/auth/login", [&app](const httplib::Request& req, httplib::Response& res) {
        Json body;
        if (!parseBody(req, res, body)) return;
        std::string token;
        uint32_t userId = 0;
        AuthStatus st = app.auth.login(body.getString("username"), body.getString("password"), token, userId);
        if (st != AuthStatus::OK) return sendError(res, 401, "bad_credentials", "wrong username or password");
        std::string name;
        uint8_t role = 0;
        app.auth.getUser(userId, name, role);
        Json j = Json::object();
        j.set("token", token).set("userId", userId).set("username", name).set("role", role == 1 ? "admin" : "student");
        sendJson(res, 200, j);
    });

    svr.Post("/auth/logout", [&app](const httplib::Request& req, httplib::Response& res) {
        uint32_t userId = 0;
        if (!requireAuth(app, req, res, userId)) return;
        app.auth.logout(bearerToken(req));
        Json j = Json::object();
        j.set("ok", true);
        sendJson(res, 200, j);
    });

    svr.Get("/rooms", [&app](const httplib::Request& req, httplib::Response& res) {
        uint32_t userId = 0;
        if (!requireAuth(app, req, res, userId)) return;
        Vec<RoomInfo> rooms = app.rooms.list(req.get_param_value("q"));
        Json arr = Json::array();
        for (size_t i = 0; i < rooms.size(); ++i) {
            Json room = roomJson(rooms[i], app.rooms.isMember(rooms[i].roomId, userId));
            std::string code;   // members can see the code, to invite classmates
            if (app.rooms.joinCodeFor(rooms[i].roomId, userId, code)) room.set("joinCode", code);
            arr.push(room);
        }
        Json j = Json::object();
        j.set("rooms", arr);
        sendJson(res, 200, j);
    });

    svr.Post("/rooms", [&app](const httplib::Request& req, httplib::Response& res) {
        uint32_t userId = 0;
        if (!requireAuth(app, req, res, userId)) return;
        Json body;
        if (!parseBody(req, res, body)) return;
        std::string name = body.getString("name");
        CreateRoomResult r{};
        bool queued = onWriter<CreateRoomResult>(app, [&app, name, userId]() {
            CreateRoomResult x{};
            x.status = app.rooms.createRoom(name, userId, nowSec(), x.roomId, x.code);
            return x;
        }, r);
        if (!queued) return sendBusy(res);
        if (r.status == RoomStatus::OK) {
            Json j = Json::object();
            j.set("roomId", r.roomId).set("joinCode", r.code);
            return sendJson(res, 201, j);
        }
        if (r.status == RoomStatus::NAME_TAKEN) return sendError(res, 409, "name_taken", "a room with that name exists");
        if (r.status == RoomStatus::BAD_INPUT) return sendError(res, 400, "bad_input", "room name: 3-47 printable characters");
        sendError(res, 500, "io_error", "could not save the room");
    });

    svr.Post(R"(/rooms/(\d+)/join)", [&app](const httplib::Request& req, httplib::Response& res) {
        uint32_t userId = 0;
        if (!requireAuth(app, req, res, userId)) return;
        uint32_t roomId = 0;
        if (!parseId(req.matches[1], roomId)) return sendError(res, 404, "not_found", "no such room");
        Json body;
        if (!parseBody(req, res, body)) return;
        std::string code = body.getString("code");
        StatusResult r{};
        bool queued = onWriter<StatusResult>(app, [&app, roomId, userId, code]() {
            StatusResult x{};
            x.status = app.rooms.join(roomId, userId, code, nowSec());
            return x;
        }, r);
        if (!queued) return sendBusy(res);
        if (r.status == RoomStatus::OK) {
            Json j = Json::object();
            j.set("roomId", roomId);
            return sendJson(res, 200, j);
        }
        if (r.status == RoomStatus::NOT_FOUND) return sendError(res, 404, "not_found", "no such room");
        if (r.status == RoomStatus::BAD_CODE) return sendError(res, 403, "bad_code", "wrong join code");
        if (r.status == RoomStatus::ALREADY_MEMBER) return sendError(res, 409, "already_member", "you are already in this room");
        sendError(res, 500, "io_error", "could not save membership");
    });

    // Delete a room and its documents (owner or admin).
    svr.Delete(R"(/rooms/(\d+))", [&app](const httplib::Request& req, httplib::Response& res) {
        uint32_t userId = 0;
        if (!requireAuth(app, req, res, userId)) return;
        uint32_t roomId = 0;
        if (!parseId(req.matches[1], roomId)) return sendError(res, 404, "not_found", "no such room");
        bool admin = isAdminUser(app, userId);
        StatusResult r{};
        bool queued = onWriter<StatusResult>(app, [&app, roomId, userId, admin]() {
            StatusResult x{};
            x.status = app.rooms.deleteRoom(roomId, userId, admin);
            if (x.status != RoomStatus::OK) return x;
            app.cache.clearRoom(roomId);
            if (app.docs.removeRoom(roomId, nowSec()) != DocStatus::OK) x.status = RoomStatus::IO_ERROR;
            return x;
        }, r);
        if (!queued) return sendBusy(res);
        if (r.status == RoomStatus::OK) {
            Json j = Json::object();
            j.set("ok", true).set("roomId", roomId);
            return sendJson(res, 200, j);
        }
        if (r.status == RoomStatus::NOT_FOUND) return sendError(res, 404, "not_found", "no such room");
        if (r.status == RoomStatus::NOT_OWNER)
            return sendError(res, 403, "not_owner", "only the person who created the room can delete it");
        sendError(res, 500, "io_error", "could not delete the room");
    });

    // List documents in a room.
    svr.Get(R"(/rooms/(\d+)/docs)", [&app](const httplib::Request& req, httplib::Response& res) {
        uint32_t userId = 0;
        if (!requireAuth(app, req, res, userId)) return;
        uint32_t roomId = 0;
        RoomInfo room;
        if (!parseId(req.matches[1], roomId) || !app.rooms.getRoom(roomId, room))
            return sendError(res, 404, "not_found", "no such room");
        if (!app.rooms.isMember(roomId, userId)) return sendDocError(res, DocStatus::NOT_MEMBER);
        std::string sort = req.get_param_value("sort");
        DocSort order = DocSort::NAME;
        if (sort == "date") order = DocSort::DATE;
        else if (sort == "size") order = DocSort::SIZE;
        else if (!sort.empty() && sort != "name")
            return sendError(res, 400, "bad_sort", "sort must be name, date or size");
        Vec<DocInfo> docs = app.docs.list(roomId, order);
        Json arr = Json::array();
        for (size_t i = 0; i < docs.size(); ++i) arr.push(docJson(app, docs[i]));
        Json j = Json::object();
        j.set("docs", arr);
        sendJson(res, 200, j);
    });

    // Upload a document to a room.
    svr.Post(R"(/rooms/(\d+)/docs)", [&app](const httplib::Request& req, httplib::Response& res) {
        uint32_t userId = 0;
        if (!requireAuth(app, req, res, userId)) return;
        uint32_t roomId = 0;
        if (!parseId(req.matches[1], roomId)) return sendError(res, 404, "not_found", "no such room");
        Json body;
        if (!parseBody(req, res, body)) return;
        std::string title = body.getString("title");
        std::string text = body.getString("text");
        DocResult r{};
        bool queued = onWriter<DocResult>(app, [&app, roomId, userId, title, text]() {
            DocResult x{};
            x.status = app.docs.upload(roomId, userId, title, text, nowSec(), x.info);
            if (x.status == DocStatus::OK) app.cache.clearRoom(roomId);
            return x;
        }, r);
        if (!queued) return sendBusy(res);
        if (r.status != DocStatus::OK) return sendDocError(res, r.status);
        app.events.append(nowSec(), userId, roomId, EV_UPLOAD, r.info.docId, 0, r.info.title);
        Json j = docJson(app, r.info);
        j.set("firstChunk", r.info.firstChunk);
        sendJson(res, 201, j);
    });

    // Delete a document.
    svr.Delete(R"(/docs/(\d+))", [&app](const httplib::Request& req, httplib::Response& res) {
        uint32_t userId = 0;
        if (!requireAuth(app, req, res, userId)) return;
        uint32_t docId = 0;
        DocInfo before;
        if (!parseId(req.matches[1], docId) || !app.docs.getDoc(docId, before))
            return sendError(res, 404, "not_found", "no such document");
        bool admin = isAdminUser(app, userId);
        DocResult r{};
        bool queued = onWriter<DocResult>(app, [&app, docId, userId, admin, before]() {
            DocResult x{};
            x.status = app.docs.remove(docId, userId, admin, nowSec());
            if (x.status == DocStatus::OK) app.cache.clearRoom(before.roomId);
            return x;
        }, r);
        if (!queued) return sendBusy(res);
        if (r.status != DocStatus::OK) return sendDocError(res, r.status);
        app.events.append(nowSec(), userId, before.roomId, EV_DELETE, docId, 0, before.title);
        Json j = Json::object();
        j.set("ok", true).set("docId", docId);
        sendJson(res, 200, j);
    });

    // Restore the most recently deleted document.
    svr.Post("/docs/undo-delete", [&app](const httplib::Request& req, httplib::Response& res) {
        uint32_t userId = 0;
        if (!requireAuth(app, req, res, userId)) return;
        DocResult r{};
        bool queued = onWriter<DocResult>(app, [&app, userId]() {
            DocResult x{};
            x.status = app.docs.undoDelete(userId, x.info);
            if (x.status == DocStatus::OK) app.cache.clearRoom(x.info.roomId);
            return x;
        }, r);
        if (!queued) return sendBusy(res);
        if (r.status != DocStatus::OK) return sendDocError(res, r.status);
        app.events.append(nowSec(), userId, r.info.roomId, EV_RESTORE, r.info.docId, 0, r.info.title);
        Json j = docJson(app, r.info);
        j.set("roomId", r.info.roomId);
        sendJson(res, 200, j);
    });

    // Read a document chunk.
    svr.Get(R"(/docs/(\d+)/chunks/(\d+))", [&app](const httplib::Request& req, httplib::Response& res) {
        uint32_t userId = 0;
        if (!requireAuth(app, req, res, userId)) return;
        if (!requireEngine(app, res)) return;
        uint32_t docId = 0, n = 0;
        DocInfo d;
        if (!parseId(req.matches[1], docId) || !parseNumber(req.matches[2], n) || !app.docs.getDoc(docId, d))
            return sendError(res, 404, "not_found", "no such document or chunk");
        if (!app.rooms.isMember(d.roomId, userId)) return sendDocError(res, DocStatus::NOT_MEMBER);
        if (n >= d.chunkCount) return sendError(res, 404, "not_found", "no such document or chunk");
        Json j = Json::object();
        j.set("docId", docId).set("n", n).set("chunkId", d.firstChunk + n)
         .set("text", app.engine->chunkText(d.firstChunk + n));
        sendJson(res, 200, j);
    });

    // Find related chunks.
    svr.Get(R"(/chunks/(\d+)/related)", [&app](const httplib::Request& req, httplib::Response& res) {
        uint32_t userId = 0;
        if (!requireAuth(app, req, res, userId)) return;
        if (!requireEngine(app, res)) return;
        uint32_t chunkId = 0;
        DocInfo d;
        if (!parseNumber(req.matches[1], chunkId) || !app.docs.findByChunk(chunkId, d))
            return sendError(res, 404, "not_found", "no such chunk");
        if (!app.rooms.isMember(d.roomId, userId)) return sendDocError(res, DocStatus::NOT_MEMBER);
        uint32_t maxN = 5;
        std::string m = req.get_param_value("max");
        if (!m.empty() && (!parseId(m, maxN) || maxN > 10))
            return sendError(res, 400, "bad_max", "max must be between 1 and 10");
        Vec<Source> rel = app.engine->related(chunkId, static_cast<int>(maxN));
        Json arr = Json::array();
        for (size_t i = 0; i < rel.size(); ++i) {
            Json s = Json::object();
            s.set("docId", rel[i].docId).set("chunkId", rel[i].chunkId).set("topicId", rel[i].topicId)
             .set("topicPath", rel[i].topicPath).set("snippet", rel[i].snippet).set("score", rel[i].score);
            arr.push(s);
        }
        Json j = Json::object();
        j.set("related", arr);
        sendJson(res, 200, j);
    });
       // Ask a question in a room.
    svr.Post(R"(/rooms/(\d+)/ask)", [&app](const httplib::Request& req, httplib::Response& res) {
       uint32_t userId = 0;
       if (!requireAuth(app, req, res, userId)) return;
       if (!requireEngine(app, res)) return;

       uint32_t roomId = 0;
       if (!requireRoomMember(app, req, res, userId, roomId)) return;

       if (app.config.getInt("read_only_lock") != 0)
           return sendError(res, 423, "read_only", "ask is temporarily locked");

       Json body;
       if (!parseBody(req, res, body)) return;

       std::string question = body.getString("question");
       std::string normalized = AnswerCache::normalize(question);

       if (normalized.empty() || normalized.size() > 1000)
           return sendError(res, 400, "bad_input", "question must contain 1-1000 characters");

       Answer answer{};

       // Cache hits do not consume the rate limit.
       if (app.cache.get(roomId, question, answer)) {
           Json j = answerJson(app, answer);
           j.set("cached", true)
            .set("limit", limitJson(app, userId, nowSec()));
           return sendJson(res, 200, j);
       }

       int total = static_cast<int>(app.config.getInt("ask_limit_x", 20));
       int windowMin = static_cast<int>(app.config.getInt("ask_window_y_min", 60));
       int64_t now = nowSec();
       int64_t windowSec = static_cast<int64_t>(windowMin) * 60;

       if (!app.limiter.tryConsume(userId, now, total, windowSec)) {
           return sendRateLimited(
               res, app.limiter.retryAfter(userId, now, windowSec));
       }

       bool queued = false;

       try {
           queued = onWorker<Answer>(
               app.modelWorker,
               [&app, roomId, question]() {
                   Answer result = app.engine->ask(roomId, question);
                   if (result.usedModel) app.cache.put(roomId, question, result);
                   return result;
               },
               answer
           );
       } catch (...) {
           app.limiter.refund(userId);
           return sendError(res, 502, "model_error", "could not generate an answer");
       }

       if (!queued) {
           app.limiter.refund(userId);
           return sendBusy(res);
       }

      if (!answer.usedModel) app.limiter.refund(userId);
      app.events.append(nowSec(), userId, roomId, EV_QUESTION, 0, 0, question);
       Json j = answerJson(app, answer);
       j.set("cached", false)
        .set("limit", limitJson(app, userId, nowSec()));

       sendJson(res, 200, j);
   });
       // Generate a quiz for a room.
    svr.Post(R"(/rooms/(\d+)/quiz)", [&app](const httplib::Request& req, httplib::Response& res) {
        uint32_t userId = 0;
        if (!requireAuth(app, req, res, userId)) return;
        if (!requireEngine(app, res)) return;

        uint32_t roomId = 0;
        if (!requireRoomMember(app, req, res, userId, roomId)) return;

        if (app.config.getInt("read_only_lock") != 0)
            return sendError(res, 423, "read_only", "quiz generation is temporarily locked");

        int count = static_cast<int>(app.config.getInt("quiz_size", 5));

        if (!req.body.empty()) {
            Json body;
            if (!parseBody(req, res, body)) return;

            const Json* countValue = body.find("count");

            if (countValue) {
                if (!countValue->isNumber())
                    return sendError(res, 400, "bad_input", "count must be a number");

                double n = countValue->asNumber();

                if (n < 1 || n > 20 || n != static_cast<int>(n))
                    return sendError(res, 400, "bad_input", "count must be an integer from 1 to 20");

                count = static_cast<int>(n);
            }
        }

        Vec<uint32_t> topicIds =
            app.engine->pickQuizTopics(userId, roomId, (count + 1) / 2);

        Vec<Question> questions;
        bool queued = false;

        try {
            queued = onWorker<Vec<Question>>(
                app.modelWorker,
                [&app, roomId, topicIds, count]() {
                    return app.engine->buildQuiz(roomId, topicIds, count);
                },
                questions
            );
        } catch (...) {
            return sendError(res, 502, "model_error", "could not generate quiz");
        }

        if (!queued) return sendBusy(res);

        if (questions.size() == 0)
            return sendError(res, 409, "no_material", "no quiz material is available");

        QuizCreateResult result{};

        try {
            queued = onWriter<QuizCreateResult>(
                app,
                [&app, userId, roomId, questions]() {
                    QuizCreateResult r{};
                    r.status = app.quizzes.create(
                        userId, roomId, questions, nowSec(), r.quizId
                    );
                    return r;
                },
                result
            );
        } catch (...) {
            return sendError(res, 500, "io_error", "could not save quiz");
        }

        if (!queued) return sendBusy(res);

        if (result.status != QuizStatus::OK)
            return sendQuizError(res, result.status);

        Json items = Json::array();

        for (size_t i = 0; i < questions.size(); ++i)
            items.push(questionJson(questions[i]));

        Json response = Json::object();
        response.set("quizId", result.quizId)
                .set("questions", items);

        sendJson(res, 201, response);
    });
        // Submit a quiz and return its graded results.
    svr.Post(R"(/quiz/(\d+)/submit)", [&app](const httplib::Request& req, httplib::Response& res) {
        uint32_t userId = 0;
        if (!requireAuth(app, req, res, userId)) return;
        if (!requireEngine(app, res)) return;

        uint32_t quizId = 0;
        if (!parseId(req.matches[1], quizId))
            return sendError(res, 404, "not_found", "quiz not found");

        Json body;
        if (!parseBody(req, res, body)) return;

        const Json* answers = body.find("answers");

        if (!answers || !answers->isArray())
            return sendError(res, 400, "bad_answers", "answers must be an array");

        Vec<uint8_t> chosen;

        for (size_t i = 0; i < answers->size(); ++i) {
            const Json& value = answers->at(i);

            if (value.isNull()) {
                chosen.push_back(kUnanswered);
                continue;
            }

            if (!value.isNumber())
                return sendError(res, 400, "bad_answers", "each answer must be null or an integer from 0 to 3");

            double n = value.asNumber();

            if (n != static_cast<int>(n) || n < 0 || n > 3)
                return sendError(res, 400, "bad_answers", "each answer must be null or an integer from 0 to 3");

            chosen.push_back(static_cast<uint8_t>(n));
        }

        QuizInfo quiz;
        RoomInfo quizRoom;
        if (app.quizzes.getQuiz(quizId, quiz) && !app.rooms.getRoom(quiz.roomId, quizRoom))
            return sendError(res, 404, "not_found", "this quiz's room was deleted");

        SubmitResult result{};

        bool queued = false;

        try {
            queued = onWriter<SubmitResult>(
                app,
                [&app, quizId, userId, chosen]() {
                    SubmitResult r{};
                    r.status = app.quizzes.submit(
                        quizId, userId, chosen, r.grade
                    );

                    if (r.status == QuizStatus::OK) {
                        Vec<AnswerResult> recorded;

                        for (size_t i = 0; i < r.grade.questions.size(); ++i) {
                            AnswerResult item{};
                            item.topicId = r.grade.questions[i].topicId;
                            item.correct =
                                r.grade.questions[i].chosen ==
                                r.grade.questions[i].correct;
                            if (item.correct)
                                r.points += r.grade.questions[i].origin == 0 ? 2 : 1;
                            recorded.push_back(item);
                        }

                        app.engine->recordResults(
                            userId,
                            r.grade.info.roomId,
                            recorded,
                            nowSec()
                        );
                    }

                    return r;
                },
                result
            );
        } catch (...) {
            return sendError(res, 500, "io_error", "could not submit quiz");
        }

        if (!queued) return sendBusy(res);

        if (result.status != QuizStatus::OK)
            return sendQuizError(res, result.status);

        app.events.append(nowSec(), userId, result.grade.info.roomId,
                          EV_QUIZ, result.grade.info.quizId, result.points, "quiz");
        app.leaderboard.add(result.grade.info.roomId, userId, result.points);

        Vec<TopicInfo> topics =
            app.engine->topics(result.grade.info.roomId);

        Json items = Json::array();

        for (size_t i = 0; i < result.grade.questions.size(); ++i) {
            const QuestionRecord& q = result.grade.questions[i];

            std::string topicPath;

            for (size_t k = 0; k < topics.size(); ++k) {
                if (topics[k].topicId == q.topicId) {
                    topicPath = topics[k].path;
                    break;
                }
            }

            Json item = Json::object();

            item.set("index", static_cast<int>(i))
                .set("correct", q.chosen == q.correct)
                .set("chosen", q.chosen == kUnanswered
                    ? Json()
                    : Json(static_cast<int>(q.chosen)))
                .set("correctOption", static_cast<int>(q.correct))
                .set("stem", fixedString(q.stem, sizeof q.stem))
                .set("topicId", q.topicId)
                .set("topicPath", topicPath)
                .set("chunkId", q.chunkId);

            items.push(item);
        }

        Json response = Json::object();

        response.set("quizId", result.grade.info.quizId)
                .set("points", result.points)
                .set("score", result.grade.info.score)
                .set("total", result.grade.info.count)
                .set("results", items);

        sendJson(res, 200, response);
    });

    // Get room leaderboard.
    svr.Get(R"(/rooms/(\d+)/leaderboard)", [&app](const httplib::Request& req, httplib::Response& res) {
        uint32_t userId = 0;
        if (!requireAuth(app, req, res, userId)) return;

        uint32_t roomId = 0;
        if (!requireRoomMember(app, req, res, userId, roomId)) return;

        uint32_t limit = 10;
        std::string topParam = req.get_param_value("top");
        if (!topParam.empty() &&
            (!parseId(topParam, limit) || limit == 0 || limit > 50))
            return sendError(res, 400, "bad_top", "top must be between 1 and 50");

        Vec<LeaderboardEntry> entries = app.leaderboard.top(roomId, limit);
        Json players = Json::array();

        for (size_t i = 0; i < entries.size(); ++i) {
            std::string username;
            uint8_t role = 0;
            app.auth.getUser(entries[i].userId, username, role);

            Json item = Json::object();
            item.set("rank", static_cast<int>(i + 1))
                .set("userId", entries[i].userId)
                .set("username", username)
                .set("score", entries[i].points);
            players.push(item);
        }

        uint32_t rank = app.leaderboard.rankOf(roomId, userId);
        Json me = Json();

        if (rank != 0) {
            me = Json::object();
            me.set("rank", rank)
              .set("score", app.leaderboard.scoreOf(roomId, userId));
        }

        Json response = Json::object();
        response.set("players", players)
                .set("me", me)
                .set("total", static_cast<int>(app.leaderboard.size(roomId)));

        sendJson(res, 200, response);
    });


    // Get room leaderboard.
    svr.Get(R"(/rooms/(\d+)/leaderboard)", [&app](const httplib::Request& req, httplib::Response& res) {
        uint32_t userId = 0;
        if (!requireAuth(app, req, res, userId)) return;

        uint32_t roomId = 0;
        if (!requireRoomMember(app, req, res, userId, roomId)) return;

        uint32_t limit = 10;
        std::string topParam = req.get_param_value("top");
        if (!topParam.empty() &&
            (!parseId(topParam, limit) || limit == 0 || limit > 50))
            return sendError(res, 400, "bad_top", "top must be between 1 and 50");

        Vec<LeaderboardEntry> entries = app.leaderboard.top(roomId, limit);
        Json players = Json::array();

        for (size_t i = 0; i < entries.size(); ++i) {
            std::string username;
            uint8_t role = 0;
            app.auth.getUser(entries[i].userId, username, role);

            Json item = Json::object();
            item.set("rank", static_cast<int>(i + 1))
                .set("userId", entries[i].userId)
                .set("username", username)
                .set("score", entries[i].points);
            players.push(item);
        }

        uint32_t rank = app.leaderboard.rankOf(roomId, userId);
        Json me = Json();

        if (rank != 0) {
            me = Json::object();
            me.set("rank", rank)
              .set("score", app.leaderboard.scoreOf(roomId, userId));
        }

        Json response = Json::object();
        response.set("players", players)
                .set("me", me)
                .set("total", static_cast<int>(app.leaderboard.size(roomId)));

        sendJson(res, 200, response);
    });


    // Get room activity feed.
    svr.Get(R"(/rooms/(\d+)/feed)", [&app](const httplib::Request& req, httplib::Response& res) {
        uint32_t userId = 0;
        if (!requireAuth(app, req, res, userId)) return;

        uint32_t roomId = 0;
        if (!requireRoomMember(app, req, res, userId, roomId)) return;

        int64_t since = 0;
        std::string sinceParam = req.get_param_value("since");
        if (!sinceParam.empty() && !parseInt64(sinceParam, since))
            return sendError(res, 400, "bad_since", "since must be a non-negative integer");

        uint64_t last = 0;
        Vec<EventInfo> events = app.events.roomSince(
            roomId,
            static_cast<uint64_t>(since),
            eventBit(EV_UPLOAD) | eventBit(EV_QUIZ),
            50,
            last
        );

        Json items = Json::array();
        for (size_t i = 0; i < events.size(); ++i)
            items.push(eventJson(app, events[i]));

        Json response = Json::object();
        response.set("events", items)
                .set("last", last);

        sendJson(res, 200, response);
    });


    // Get personal learning progress across rooms.
    svr.Get("/me/progress", [&app](const httplib::Request& req, httplib::Response& res) {
        uint32_t userId = 0;
        if (!requireAuth(app, req, res, userId)) return;
        if (!requireEngine(app, res)) return;

        int64_t from = 0;
        int64_t to = nowSec();

        std::string fromParam = req.get_param_value("from");
        std::string toParam = req.get_param_value("to");

        if (!fromParam.empty() && !parseInt64(fromParam, from))
            return sendError(res, 400, "bad_from", "from must be a non-negative integer");

        if (!toParam.empty() && !parseInt64(toParam, to))
            return sendError(res, 400, "bad_to", "to must be a non-negative integer");

        if (from > to)
            return sendError(res, 400, "bad_range", "from must not be greater than to");

        Vec<RoomInfo> rooms;

        std::string roomParam = req.get_param_value("room");
        if (!roomParam.empty()) {
            uint32_t roomId = 0;
            RoomInfo room;

            if (!parseId(roomParam, roomId))
                return sendError(res, 404, "not_found", "no such room");

            if (!app.rooms.getRoom(roomId, room))
                return sendError(res, 404, "not_found", "no such room");

            if (!app.rooms.isMember(roomId, userId))
                return sendError(res, 403, "not_member", "join the room first");

            rooms.push_back(room);
        } else {
            rooms = app.rooms.roomsOf(userId);
        }

        Json roomArray = Json::array();

        for (size_t i = 0; i < rooms.size(); ++i) {
            const RoomInfo& room = rooms[i];

            Vec<TopicMastery> topics = app.engine->mastery(userId, room.roomId);
            Json mastery = Json::array();

            for (size_t k = 0; k < topics.size(); ++k) {
                Json item = Json::object();
                item.set("topicId", topics[k].topicId)
                    .set("path", topics[k].path)
                    .set("mastery", topics[k].ema)
                    .set("label", masteryLabel(topics[k].ema))
                    .set("attempts", topics[k].attempts)
                    .set("correct", topics[k].correct)
                    .set("lastSeen", topics[k].lastSeen);
                mastery.push(item);
            }

            Vec<EventInfo> history = app.events.forUser(
                userId, room.roomId, from, to
            );

            Json historyArray = Json::array();
            for (size_t k = 0; k < history.size(); ++k)
                historyArray.push(eventJson(app, history[k]));

            Json leaderboard = Json::object();
            leaderboard.set("rank", app.leaderboard.rankOf(room.roomId, userId))
                       .set("points", app.leaderboard.scoreOf(room.roomId, userId));

            Json item = Json::object();
            item.set("roomId", room.roomId)
                .set("room", room.name)
                .set("mastery", mastery)
                .set("history", historyArray)
                .set("leaderboard", leaderboard);

            roomArray.push(item);
        }

        Json response = Json::object();
        response.set("from", from)
                .set("to", to)
                .set("rooms", roomArray);

        sendJson(res, 200, response);
    });

}
