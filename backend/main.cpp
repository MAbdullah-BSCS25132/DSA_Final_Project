#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <memory>
#include <string>

#include "KnowledgeEngine.h"
#include "core/App.h"
#include "http/Api.h"

static httplib::Server* g_server = nullptr;

static void onSignal(int) {
    if (g_server) g_server->stop();
}

int main(int argc, char** argv) {
    std::string dataDir = "data";
    int port = 8080;
    bool useMock = false;
    int positional = 0;

    for (int i = 1; i < argc; ++i) {
        std::string a = argv[i];

        if (a == "--mock") {
            useMock = true;
        } else if (positional == 0) {
            dataDir = a;
            ++positional;
        } else if (positional == 1) {
            port = std::atoi(a.c_str());
            ++positional;
        }
    }

    std::filesystem::create_directories(dataDir);

    std::unique_ptr<IKnowledgeEngine> engine(
        useMock ? makeMockEngine() : makeEngine()
    );

    if (!engine) {
        std::fprintf(stderr,
            "no engine available (run with --mock to use the mock engine)\n");
        return 1;
    }

    AppContext app;

    if (!app.open(dataDir, engine.get())) {
        std::fprintf(stderr, "cannot open data files in %s\n", dataDir.c_str());
        return 1;
    }

    app.writer.start();
    app.modelWorker.start();

    httplib::Server svr;
    registerRoutes(svr, app);

    g_server = &svr;
    std::signal(SIGINT, onSignal);
    std::signal(SIGTERM, onSignal);

    std::printf("studyrag_server on port %d, data in %s (%s engine)\n",
        port, dataDir.c_str(), useMock ? "mock" : "real");

    bool ok = svr.listen("0.0.0.0", port);

    app.writer.stop();
    app.modelWorker.stop();

    if (!ok) {
        std::fprintf(stderr, "could not listen on port %d\n", port);
        return 1;
    }

    return 0;
}
