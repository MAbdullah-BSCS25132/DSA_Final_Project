#include <cmath>
#include <cstdio>
#include <fstream>
#include <string>
#include "check.h"
#include "core/Config.h"

static bool near(double a, double b) { return std::fabs(a - b) < 1e-9; }

void test_config() {
    const char* p = "srag_test_config.bin";
    std::remove(p);
    {
        Config c;
        CHECK(c.open(p));
        // defaults from the plan
        CHECK(c.getInt("ask_limit_x") == 20);
        CHECK(c.getInt("ask_window_y_min") == 60);
        CHECK(c.getInt("chunk_words") == 200);
        CHECK(c.getInt("chunk_overlap") == 30);
        CHECK(c.getInt("top_k") == 4);
        CHECK(c.getInt("context_tokens") == 1024);
        CHECK(c.getInt("quiz_size") == 5);
        CHECK(c.getInt("max_upload_kb") == 512);
        CHECK(c.getInt("read_only_lock") == 0);
        CHECK(c.getInt("llm_provider") == 0);
        CHECK(near(c.getReal("hybrid_alpha"), 0.6));
        CHECK(near(c.getReal("mastery_beta"), 0.3));
        CHECK(c.getInt("no_such_key", 77) == 77);

        // valid changes
        CHECK(c.setInt("ask_limit_x", 5));
        CHECK(c.setReal("hybrid_alpha", 0.8));
        CHECK(c.setInt("llm_provider", 2));
        CHECK(c.getInt("ask_limit_x") == 5);

        // invalid changes leave the value alone
        CHECK(!c.setInt("ask_limit_x", 0));              // below range
        CHECK(!c.setInt("no_such_key", 1));              // unknown key
        CHECK(!c.setInt("hybrid_alpha", 1));             // real setting, int call
        CHECK(!c.setReal("ask_limit_x", 3.0));           // int setting, real call
        CHECK(!c.setReal("hybrid_alpha", 1.5));          // above range
        CHECK(!c.setInt("llm_provider", 3));
        CHECK(c.getInt("ask_limit_x") == 5);
        CHECK(near(c.getReal("hybrid_alpha"), 0.8));

        // settings handed to the engine
        EngineConfig e = c.toEngineConfig();
        CHECK(e.chunkWords == 200 && e.chunkOverlap == 30 && e.topK == 4 && e.contextTokens == 1024);
        CHECK(std::fabs(e.hybridAlpha - 0.8f) < 1e-6f);
        CHECK(std::fabs(e.beta - 0.3f) < 1e-6f);
        CHECK(e.llmProvider == "local_fallback");
        CHECK(Config::providerName(0) == std::string("python_bridge"));
        CHECK(Config::providerName(1) == std::string("class_api"));
    }
    {   // restart: changes are still there, nothing is duplicated
        Config c;
        CHECK(c.open(p));
        CHECK(c.getInt("ask_limit_x") == 5);
        CHECK(near(c.getReal("hybrid_alpha"), 0.8));
        CHECK(c.getInt("llm_provider") == 2);
        CHECK(c.getInt("chunk_words") == 200);
        std::ifstream in(p, std::ios::binary | std::ios::ate);
        CHECK((long long)in.tellg() == 16 + 12 * 48);
    }
    std::remove(p);
}
