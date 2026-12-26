#include <string>
#include "check.h"
#include "http/Json.h"

void test_json() {
    {
        Json j;
        CHECK(Json::parse(R"({"name":"Ali","age":21,"ok":true,"none":null,"score":0.545,"tags":["a","b",3],"nested":{"x":-5}})", j));
        CHECK(j.isObject());
        CHECK(j.getString("name") == "Ali");
        CHECK(j.getInt("age") == 21);
        CHECK(j.getBool("ok"));
        CHECK(j.find("none") && j.find("none")->isNull());
        CHECK(j.getNumber("score") > 0.5449 && j.getNumber("score") < 0.5451);
        const Json* tags = j.find("tags");
        CHECK(tags && tags->isArray() && tags->size() == 3);
        CHECK(tags->at(0).asString() == "a" && tags->at(2).asNumber() == 3);
        CHECK(j.find("nested")->getInt("x") == -5);
        CHECK(j.getString("missing", "dflt") == "dflt");
        CHECK(j.getInt("name", 9) == 9);
        CHECK(j.getBool("age", true));
    }
    {
        Json j;
        CHECK(Json::parse("  [ ] ", j) && j.isArray() && j.size() == 0);
        CHECK(Json::parse("{}", j) && j.isObject());
        CHECK(Json::parse("12.5e2", j) && j.asNumber() == 1250);
        CHECK(Json::parse("\"hi\"", j) && j.asString() == "hi");
        CHECK(Json::parse(R"("line\nbreak \"q\" \\ \/ \t")", j));
        CHECK(j.asString() == "line\nbreak \"q\" \\ / \t");
        CHECK(Json::parse(R"("caf\u00e9 \u20ac \ud83d\ude00")", j));
        CHECK(j.asString() == "caf\xC3\xA9 \xE2\x82\xAC \xF0\x9F\x98\x80");
    }
    {
        Json j;
        CHECK(!Json::parse("", j));
        CHECK(!Json::parse("{", j));
        CHECK(!Json::parse("{\"a\":1,}", j));
        CHECK(!Json::parse("[1,2,]", j));
        CHECK(!Json::parse("{\"a\" 1}", j));
        CHECK(!Json::parse("{'a':1}", j));
        CHECK(!Json::parse("\"unterminated", j));
        CHECK(!Json::parse("{\"a\":1} extra", j));
        CHECK(!Json::parse("nul", j));
        CHECK(!Json::parse("01x", j));
        CHECK(!Json::parse("1.", j));
        CHECK(!Json::parse("\"bad \\q escape\"", j));
        CHECK(!Json::parse("\"\\ud83d alone\"", j));
        CHECK(!Json::parse(std::string("\"tab\there\""), j));
        CHECK(!Json::parse(std::string(100, '[') + std::string(100, ']'), j));
        CHECK(Json::parse(std::string(30, '[') + std::string(30, ']'), j));
    }
    {
        Json j = Json::object();
        j.set("id", 7).set("name", "Q&A \"room\"\n").set("ok", true).set("ratio", 0.25);
        Json arr = Json::array();
        arr.push(1).push("two").push(Json());
        j.set("list", arr);
        j.set("id", 8);
        std::string s = j.dump();
        CHECK(s == "{\"id\":8,\"name\":\"Q&A \\\"room\\\"\\n\",\"ok\":true,\"ratio\":0.25,\"list\":[1,\"two\",null]}");
        Json back;
        CHECK(Json::parse(s, back));
        CHECK(back.dump() == s);
        CHECK(back.getString("name") == "Q&A \"room\"\n");
        CHECK(Json(std::string("a\x01" "b")).dump() == "\"a\\u0001b\"");
        CHECK(Json(1234567890123LL).dump() == "1234567890123");
        CHECK(Json(uint32_t(4000000000u)).dump() == "4000000000");
        CHECK(Json().dump() == "null");
        CHECK(Json::array().dump() == "[]");
        CHECK(Json::object().dump() == "{}");
    }
}
