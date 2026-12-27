// mkcoedit_server: a co-edit session without an editor window (docs/CONTRACT.md "Co-edit session"). Every editor joins it; none of them
// has to stay for the others to go on. The scene is saved to --save every few seconds and when the server is stopped (Ctrl+C), and with it the
// painted files (heightmaps, splat maps, scatter layers) and the tables that changed: into the assets folder --save is in, else <--save file>.assets.
//   mkcoedit_server <scene file> [--port N] [--lan] [--token T] [--assets <folder>] [--save <file>] [--save-every <seconds>]
// --assets: where the painted files are read from (default: the assets folder the scene is in)
#include "SessionFiles.h"

#include "mkcontract/CoeditNet.h"
#include "mkcontract/CoeditSession.h"
#include "mkcontract/Files.h"

#include <algorithm>
#include <chrono>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <thread>
#include <vector>

using namespace mkcontract::coedit;

namespace {
volatile std::sig_atomic_t g_stop = 0;
void onSignal(int) { g_stop = 1; }

} // namespace

int main(int argc, char** argv) {
    std::string scenePath, savePath, token, assets;
    int port = 7777, saveEvery = 5;
    bool lan = false;
    for (int i = 1; i < argc; ++i) {
        if (!std::strcmp(argv[i], "--port") && i + 1 < argc) port = std::atoi(argv[++i]);
        else if (!std::strcmp(argv[i], "--lan")) lan = true;
        else if (!std::strcmp(argv[i], "--token") && i + 1 < argc) token = argv[++i];
        else if (!std::strcmp(argv[i], "--assets") && i + 1 < argc) assets = argv[++i];
        else if (!std::strcmp(argv[i], "--save") && i + 1 < argc) savePath = argv[++i];
        else if (!std::strcmp(argv[i], "--save-every") && i + 1 < argc) saveEvery = std::atoi(argv[++i]);
        else if (argv[i][0] != '-') scenePath = argv[i];
    }
    if (scenePath.empty()) {
        std::fprintf(stderr, "usage: mkcoedit_server <scene file> [--port N] [--lan] [--token T] [--assets <folder>] [--save <file>] [--save-every <seconds>]\n");
        return 2;
    }
    std::string text;
    if (!mkcontract::readFile(scenePath, text)) {
        std::fprintf(stderr, "cannot read %s\n", scenePath.c_str());
        return 1;
    }
    if (lan && token.empty()) token = net::roomToken();
    Server server(text, {}, 1000, token); // the first editor's version and object kinds are the ones for everybody
    if (!server.valid()) {
        std::fprintf(stderr, "%s: %s\n", scenePath.c_str(), server.error().c_str());
        return 1;
    }
    SessionFiles files(assets.empty() ? assetsFolderOf(scenePath) : assets, savePath);
    server.painted().setBaseReader([&files](const std::string& file, char kind, PaintedFiles::Base& out) { return files.read(file, kind, out); });
    net::Host host;
    std::string error;
    if (!host.listen(static_cast<uint16_t>(port), error, lan)) {
        std::fprintf(stderr, "%s\n", error.c_str());
        return 1;
    }
    std::signal(SIGINT, onSignal);
    std::signal(SIGTERM, onSignal);
    std::printf("SERVER listening on %s port %u%s%s\n", lan ? "every network card," : "127.0.0.1,", host.port(), token.empty() ? "" : ", room token ", token.c_str());
    std::fflush(stdout);

    uint64_t savedAt = 0;
    const auto save = [&] {
        std::vector<std::string> problems;
        savedAt = server.seq();
        const bool ok = files.save(server, problems);
        for (const std::string& p : problems) std::fprintf(stderr, "%s\n", p.c_str());
        std::fflush(stderr);
        return ok;
    };
    using Clock = std::chrono::steady_clock;
    auto nextSave = Clock::now() + std::chrono::seconds(saveEvery);
    while (!g_stop) {
        host.poll(server);
        if (!savePath.empty() && server.seq() != savedAt && Clock::now() > nextSave) {
            const auto start = Clock::now();
            if (!save()) savedAt = UINT64_MAX; // tried again
            // Packing a big heightmap takes a while and the editors wait meanwhile: at most a tenth of the time goes into it
            nextSave = Clock::now() + std::max<Clock::duration>(std::chrono::seconds(saveEvery), 10 * (Clock::now() - start));
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(2));
    }
    const bool saved = savePath.empty() || save();
    std::printf("SERVER stopped after %llu ops\n", static_cast<unsigned long long>(server.seq()));
    return saved ? 0 : 1;
}
