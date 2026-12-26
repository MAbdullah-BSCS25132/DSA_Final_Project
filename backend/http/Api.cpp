
#include "http/Api.h"

#include <ctime>
#include <exception>
#include <functional>
#include <future>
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
bool onWriter(AppContext& app, std::function<R()> f, R& out) {
    auto p = std::make_shared<std::promise<R>>();
    std::future<R> fut = p->get_future();
    bool queued = app.writer.submit([p, f]() {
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

struct SignupResult { AuthStatus status; uint32_t userId; };
struct CreateRoomResult { RoomStatus status; uint32_t roomId; std::string code; };
struct StatusResult { RoomStatus status; };
struct DocResult { DocStatus status; DocInfo info; };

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

bool requireEngine(AppContext& app, httplib::Response& res) {
    if (app.engine) return true;
    sendError(res, 503, "no_engine", "the knowledge engine is not running");
    return false;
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
        for (size_t i = 0; i < rooms.size(); ++i)
            arr.push(roomJson(rooms[i], app.rooms.isMember(rooms[i].roomId, userId)));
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
}
