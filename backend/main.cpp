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
    std::string dataDir = argc > 1 ? argv[1] : "data";
    int port = argc > 2 ? std::atoi(argv[2]) : 8080;
    std::filesystem::create_directories(dataDir);

    std::unique_ptr<IKnowledgeEngine> engine(makeMockEngine());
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

    std::printf("studyrag_server on port %d, data in %s\n", port, dataDir.c_str());
    bool ok = svr.listen("0.0.0.0", port);
    app.writer.stop();
    app.modelWorker.stop();
    if (!ok) {
        std::fprintf(stderr, "could not listen on port %d\n", port);
        return 1;
    }
    return 0;
}
