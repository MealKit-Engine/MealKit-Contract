// mkcoedit_server: a co-edit session without an editor window (docs/CONTRACT.md "Co-edit session"). Every editor joins it; none of them
// has to stay for the others to go on. The scene is saved to --save every few seconds and when the server is stopped (Ctrl+C).
//   mkcoedit_server <scene file> [--port N] [--lan] [--token T] [--save <file>] [--save-every <seconds>]
#include "mkcontract/CoeditNet.h"
#include "mkcontract/CoeditSession.h"
#include "mkcontract/Files.h"

#include <chrono>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <sstream>
#include <thread>

using namespace mkcontract::coedit;

namespace {
volatile std::sig_atomic_t g_stop = 0;
void onSignal(int) { g_stop = 1; }

} // namespace

int main(int argc, char** argv) {
    std::string scenePath, savePath, token;
    int port = 7777, saveEvery = 5;
    bool lan = false;
    for (int i = 1; i < argc; ++i) {
        if (!std::strcmp(argv[i], "--port") && i + 1 < argc) port = std::atoi(argv[++i]);
        else if (!std::strcmp(argv[i], "--lan")) lan = true;
        else if (!std::strcmp(argv[i], "--token") && i + 1 < argc) token = argv[++i];
        else if (!std::strcmp(argv[i], "--save") && i + 1 < argc) savePath = argv[++i];
        else if (!std::strcmp(argv[i], "--save-every") && i + 1 < argc) saveEvery = std::atoi(argv[++i]);
        else if (argv[i][0] != '-') scenePath = argv[i];
    }
    if (scenePath.empty()) {
        std::fprintf(stderr, "usage: mkcoedit_server <scene file> [--port N] [--lan] [--token T] [--save <file>] [--save-every <seconds>]\n");
        return 2;
    }
    std::ifstream in(scenePath, std::ios::binary);
    std::stringstream text;
    text << in.rdbuf();
    if (!in) {
        std::fprintf(stderr, "cannot read %s\n", scenePath.c_str());
        return 1;
    }
    if (lan && token.empty()) token = net::roomToken();
    Server server(text.str(), {}, 1000, token); // the first editor's version and object kinds are the ones for everybody
    if (!server.valid()) {
        std::fprintf(stderr, "%s: %s\n", scenePath.c_str(), server.error().c_str());
        return 1;
    }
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
    auto lastSave = std::chrono::steady_clock::now();
    while (!g_stop) {
        host.poll(server);
        if (!savePath.empty() && server.seq() != savedAt && std::chrono::steady_clock::now() - lastSave > std::chrono::seconds(saveEvery)) {
            if (mkcontract::writeFile(savePath, server.doc().text())) savedAt = server.seq();
            lastSave = std::chrono::steady_clock::now();
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(2));
    }
    if (!savePath.empty() && !mkcontract::writeFile(savePath, server.doc().text())) std::fprintf(stderr, "cannot save %s\n", savePath.c_str());
    std::printf("SERVER stopped after %llu ops\n", static_cast<unsigned long long>(server.seq()));
    return 0;
}
