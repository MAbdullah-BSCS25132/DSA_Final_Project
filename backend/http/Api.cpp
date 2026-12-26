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

bool parseId(const std::string& s, uint32_t& id) {
    if (s.empty() || s.size() > 9) return false;
    uint32_t v = 0;
    for (char c : s) {
        if (c < '0' || c > '9') return false;
        v = v * 10 + static_cast<uint32_t>(c - '0');
    }
    id = v;
    return v != 0;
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

Json roomJson(const RoomInfo& r, bool isMember) {
    Json j = Json::object();
    j.set("roomId", r.roomId).set("name", r.name).set("ownerId", r.ownerId)
     .set("createdAt", r.createdAt).set("locked", r.locked)
     .set("memberCount", r.memberCount).set("member", isMember);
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
}
