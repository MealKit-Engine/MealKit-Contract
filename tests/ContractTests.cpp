// mkcontract tests (no network, no window): writes a fake user folder, tools and live info files under the build folder and reads them back.
//   mkcontract_tests   PASS or FAILED at the end
#include "../src/Sockets.h"
#include "../tools/SessionFiles.h"
#include "mkcontract/Client.h"
#include "mkcontract/Coedit.h"
#include "mkcontract/CoeditNet.h"
#include "mkcontract/CoeditSession.h"
#include "mkcontract/Events.h"
#include "mkcontract/Files.h"
#include "mkcontract/Formats.h"
#include "mkcontract/Json.h"
#include "mkcontract/Live.h"
#include "mkcontract/Modules.h"
#include "mkcontract/Preview.h"
#include "mkcontract/Project.h"
#include "mkcontract/References.h"
#include "mkcontract/Text.h"
#include "mkcontract/Tool.h"
#include "mkcontract/User.h"
#include "mkcontract/Write.h"

#include <algorithm>
#include <atomic>
#include <cctype>
#include <chrono>
#include <map>
#include <deque>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <functional>
#include <memory>
#include <mutex>
#include <random>
#include <thread>
#include <string>

namespace fs = std::filesystem;
using namespace mkcontract;

namespace {

int g_failures = 0;

#define CHECK(cond)                                                                                                    \
    do {                                                                                                               \
        if (!(cond)) {                                                                                                 \
            std::printf("  FAIL %s (%s:%d)\n", #cond, __FILE__, __LINE__);                                             \
            ++g_failures;                                                                                              \
        }                                                                                                              \
    } while (0)

std::string str(const fs::path& p) { return utf8Of(p); }

void setUserDirectory(const fs::path& dir) {
#if defined(_WIN32)
    _putenv_s("MEALKIT_USER_DIR", str(dir).c_str());
#else
    setenv("MEALKIT_USER_DIR", str(dir).c_str(), 1);
#endif
}

void testText() {
    const std::vector<std::string> lines = splitLines("\xEF\xBB\xBF# comment\r\n\n  @format tool 2 \r\nname  Audio\n");
    CHECK(lines.size() == 3 && lines[0] == "# comment" && lines[1] == "@format tool 2" && lines[2] == "name  Audio");

    FormatLine f;
    CHECK(parseFormatLine("name x", f) == FormatParse::NotFormat);
    CHECK(parseFormatLine("@format scene 4", f) == FormatParse::Ok && f.kind == "scene" && f.version == 4);
    CHECK(parseFormatLine("@format scene", f) == FormatParse::Malformed);
    CHECK(parseFormatLine("@format scene 0", f) == FormatParse::Malformed);
    CHECK(parseFormatLine("@format scene 2x", f) == FormatParse::Malformed);
    CHECK(parseFormatLine("@version 2", f) == FormatParse::Malformed);
    CHECK(formatLine("table", 1) == "@format table 1");

    std::string k, v;
    CHECK(splitKeyValue("name  My Game ", k, v) && k == "name" && v == "My Game");
    CHECK(splitKeyValue("language=ko", k, v) && k == "language" && v == "ko");
    CHECK(splitKeyValue("flag", k, v) && k == "flag" && v.empty());
    CHECK(!splitKeyValue("# name x", k, v) && !splitKeyValue("@format x 1", k, v) && !splitKeyValue("  ", k, v));
    CHECK(splitWords(" .table\t.wav ") == (std::vector<std::string>{".table", ".wav"}));
}

void testFiles(const fs::path& root) {
    const std::string list = str(root / "lists" / "a.txt");
    CHECK(writeList(list, {"one", "two"}));
    CHECK(readList(list) == (std::vector<std::string>{"one", "two"}));
    CHECK(readList(str(root / "missing.txt")).empty());

    // A save replaces the whole file or nothing, and says when it failed
    const std::string saved = str(root / "save" / "a.txt");
    CHECK(writeFile(saved, "long first text") && writeFile(saved, "second"));
    std::string readBack;
    CHECK(readFile(saved, readBack) && readBack == "second");
    CHECK(std::distance(fs::directory_iterator(root / "save"), fs::directory_iterator{}) == 1); // no temporary file left
    CHECK(!writeFile(str(root / "save"), "a folder"));
#if !defined(_WIN32)
    if (fs::exists("/dev/full")) CHECK(!writeFile("/dev/full", "x")); // a full disk
    fs::permissions(saved, fs::perms::owner_read | fs::perms::owner_write | fs::perms::owner_exec);
    fs::create_symlink("a.txt", root / "save" / "link.txt");
    CHECK(writeFile(str(root / "save" / "link.txt"), "through the link"));
    CHECK(fs::is_symlink(root / "save" / "link.txt") && readFile(saved, readBack) && readBack == "through the link");
    CHECK((fs::status(saved).permissions() & fs::perms::owner_exec) != fs::perms::none);
    fs::permissions(saved, fs::perms::owner_read);
    CHECK(!writeFile(saved, "read-only"));
    fs::permissions(saved, fs::perms::owner_all);
#endif

    const std::string keys = str(root / "keys.txt");
    CHECK(writeFile(keys, "# c\n@format settings 1\nlanguage ko\ntoolPath A\ntoolPath B\n"));
    CHECK(readKey(keys, "language") == "ko");
    CHECK(readKey(keys, "missing").empty());
    CHECK(readKeys(keys, "toolPath") == (std::vector<std::string>{"A", "B"}));

    const std::string dir = str(root / "lists");
    CHECK(sameDirectory(dir, dir + "/"));
    CHECK(sameDirectory(dir, str(root / "lists" / ".." / "lists")));
    CHECK(!sameDirectory(dir, str(root)));
#if defined(_WIN32)
    std::string upper = dir;
    for (char& c : upper) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    CHECK(sameDirectory(dir, upper));
#endif
    std::vector<std::string> l = {dir, str(root)};
    CHECK(containsDirectory(l, dir + "/"));
    eraseDirectory(l, dir);
    CHECK(l.size() == 1);
}

void testUser(const fs::path& root) {
    const fs::path user = root / "user";
    setUserDirectory(user);
    CHECK(sameDirectory(userDirectory(), str(user)));
    const std::string a = str(root / "games" / "A"), b = str(root / "games" / "B"), c = str(root / "games" / "C");
    addRecentProject(a);
    addRecentProject(b);
    addRecentProject(a + "/"); // same folder: moves to the top
    std::vector<std::string> recent = recentProjects();
    CHECK(recent.size() == 2 && sameDirectory(recent[0], a) && sameDirectory(recent[1], b));
    setFavoriteProject(b, true);
    CHECK(favoriteProjects().size() == 1);
    replaceProjectDirectory(b, c);
    recent = recentProjects();
    CHECK(sameDirectory(recent[1], c) && sameDirectory(favoriteProjects()[0], c));
    removeRecentProject(c);
    CHECK(recentProjects().size() == 1 && favoriteProjects().empty());
    for (int i = 0; i < 120; ++i) addRecentProject(str(root / "many" / std::to_string(i)));
    CHECK(recentProjects().size() == kMaxRecent);

    addEngine(a);
    addEngine(a + "/");
    CHECK(addedEngines().size() == 1);

    writeFile(userPath(kEditorSettings), "# editor\nlanguage en\ntoolPath " + str(root / "extra") + "\n");
    CHECK(editorSetting("language") == "en");
    CHECK(toolPaths().size() == 1);
    CHECK(setEditorSetting("language", "ko") && editorSetting("language") == "ko" && toolPaths().size() == 1);
    std::string settings;
    readFile(userPath(kEditorSettings), settings);
    CHECK(settings.rfind("# editor\nlanguage ko\n", 0) == 0); // the comment and the line's place are kept
    CHECK(setEditorSetting("language", "") && editorSetting("language").empty() && toolPaths().size() == 1);
}

void testTools(const fs::path& root) {
    const fs::path installed = root / "user" / kToolsFolder;
    writeFile(str(installed / "audio" / kToolManifest),
              "# MealKit tool manifest\n@format tool 1\nname Audio\nexe bin/MealKitAudio.exe\nversion 0.2.0\nprotocol 1\nopens .events .wav\n"
              "summary Game sound events\nicon audio\n");
    writeFile(str(installed / "broken" / kToolManifest), "name Broken\nexe x.exe\n"); // no protocol
    writeFile(str(installed / "newer" / kToolManifest), "@format tool 2\nname Newer\nexe n.exe\nprotocol 1\nshape round\nchecks 1\n");
    // A toolPath folder that is itself a tool, with a name that's already taken: the first one (installed) wins
    writeFile(str(root / "extra" / kToolManifest), "@format tool 1\nname Audio\nexe other.exe\nprotocol 1\n");

    ToolManifest t;
    std::string error;
    CHECK(readToolManifest(str(installed / "audio"), t, &error));
    CHECK(t.name == "Audio" && t.version == "0.2.0" && t.protocol == 1 && t.warnings.empty());
    CHECK(t.opens == (std::vector<std::string>{".events", ".wav"}));
    CHECK(t.summary == "Game sound events" && t.icon == "audio");
    CHECK(pathOf(t.exe).is_absolute() && pathOf(t.exe).filename() == "MealKitAudio.exe");
    CHECK(!readToolManifest(str(installed / "broken"), t, &error) && !error.empty());
    CHECK(!readToolManifest(str(root / "nothing"), t, &error));
    CHECK(readToolManifest(str(installed / "newer"), t) && t.warnings.size() == 2 && t.checks); // newer format + unknown key

    const std::vector<std::string> roots = toolSearchRoots();
    CHECK(roots.size() == 2);
    std::vector<std::string> errors;
    const std::vector<ToolManifest> tools = findTools(roots, &errors);
    CHECK(tools.size() == 2 && tools[0].name == "Audio" && tools[1].name == "Newer");
    CHECK(tools.size() == 2 && pathOf(tools[0].exe).filename() == "MealKitAudio.exe");
    CHECK(errors.size() == 1);

    CHECK(writeAvailableTools({{"MkRender", "0.2.0", "Scenes\tand materials", "render"}, {"MkUI", "0.1.5", "", ""}}));
    const std::vector<AvailableTool> available = readAvailableTools();
    CHECK(available.size() == 2 && available[0].name == "MkRender" && available[0].summary == "Scenes and materials" && available[0].icon == "render");
    CHECK(available.size() == 2 && available[1].version == "0.1.5" && available[1].summary.empty());
    // A command line folder comes first and overrides
    CHECK(findTools(toolSearchRoots({str(root / "extra")}))[0].exe.find("other.exe") != std::string::npos);

    // An MCP server: only for hosts that ask for every tool, with the command an AI client starts
    writeFile(str(installed / "mcp" / kToolManifest), "@format tool 1\nname Bridge\nexe server.mjs\nprotocol 1\nkind mcp\nruntime node\n");
    CHECK(findTools(roots).size() == 2);
    const std::vector<ToolManifest> every = findTools(roots, nullptr, true);
    CHECK(every.size() == 3 && every[1].name == "Bridge" && !every[1].hasWindow() && every[1].warnings.empty() && every[0].hasWindow());
    CHECK(every.size() == 3 && toolCommand(every[1], "/p q") == (std::vector<std::string>{"node", every[1].exe, "--project", "/p q"}));
    CHECK(toolCommand(every[0]) == std::vector<std::string>{every[0].exe});
}

void testJson() {
    Json j;
    const char* text = R"( {"a":1.5,"b":[true,false,null],"c":{"d":"x\"y\\z\n"},"e":"é😀"} )";
    CHECK(Json::parse(text, j));
    CHECK(j.type == Json::Type::Object && j["a"].num() == 1.5);
    CHECK(j["b"].array.size() == 3 && j["b"].array[0].flag() && !j["b"].array[1].flag(true) && j["b"].array[2].type == Json::Type::Null);
    CHECK(j["c"]["d"].str() == "x\"y\\z\n");
    CHECK(j["e"].str() == "\xC3\xA9\xF0\x9F\x98\x80");
    CHECK(j["missing"]["deeper"].str("none") == "none");
    CHECK(!Json::parse("{\"a\":1} extra", j));
    CHECK(!Json::parse("{\"a\":", j));
    CHECK(!Json::parse("", j));
    std::string deep(40, '[');
    CHECK(!Json::parse(deep + std::string(40, ']'), j));

    const std::string written = jsonString("q\"\\\n\t\x01");
    CHECK(written == "\"q\\\"\\\\\\n\\t\\u0001\"");
    CHECK(Json::parse(written, j) && j.str() == "q\"\\\n\t\x01");
    CHECK(jsonList({"a", "b"}) == "[\"a\",\"b\"]" && jsonList({}) == "[]");
}

void testLive(const fs::path& root) {
    const fs::path project = root / "project";
    live::Instance in;
    in.protocol = live::kProtocol;
    in.kind = "editor";
    in.pid = 1234;
    in.port = 27220;
    in.token = "abc";
    in.project = "Game \"1\"";
    in.engine = "0.7.6";
    in.url = "http://127.0.0.1:27220/abc/";
    CHECK(live::infoFileName("editor", 1234) == "editor-1234.json");
    CHECK(live::infoFilePid("game-77.json") == 77 && live::infoFilePid("x.json") == 0);
    writeFile(str(project / live::kInfoFolder / live::infoFileName(in.kind, in.pid)), live::infoJson(in));
    writeFile(str(project / live::kInfoFolder / "game-5.json"), "{\"kind\":\"game\"}"); // no port/token: skipped
    writeFile(str(project / live::kInfoFolder / "notes.txt"), "{}");
    const std::vector<live::Instance> found = live::findInstances(str(project));
    CHECK(found.size() == 1);
    if (found.size() == 1) {
        const live::Instance& f = found[0];
        CHECK(f.kind == "editor" && f.pid == 1234 && f.port == 27220 && f.token == "abc" && f.project == in.project &&
              f.engine == "0.7.6" && f.url == in.url && f.protocol == live::kProtocol);
    }
    CHECK(live::findInstances(str(root / "nowhere")).empty());

    CHECK(live::urlEncode("a b/é~") == "a%20b%2F%C3%A9~");
    live::Instance closed;
    closed.port = 1; // nothing listens on port 1
    closed.token = "x";
    CHECK(live::request(closed, "GET", "api/hello", {}, 100).status == 0);
}

// A game's live server, as small as the clients need it: hello, assets/preview (or effects/preview, as before) and the event stream
class FakeGame {
public:
    std::string services = "[\"assets\"]";
    bool playing = true;
    std::map<std::string, std::string> shown; // by the path or name asked for
    std::vector<std::string> requests;
    std::mutex mutex;

    void start(const std::string& project, uint32_t pid) {
        using namespace live::detail;
        startup();
        m_socket = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
        sockaddr_in a{};
        a.sin_family = AF_INET;
        a.sin_addr.s_addr = htonl(0x7F000001u);
        CHECK(bind(m_socket, reinterpret_cast<sockaddr*>(&a), sizeof(a)) == 0 && listen(m_socket, 8) == 0);
        socklen_t size = sizeof(a);
        getsockname(m_socket, reinterpret_cast<sockaddr*>(&a), &size);
        setTimeout(m_socket, 20);
        live::Instance in;
        in.protocol = live::kProtocol;
        in.kind = "game";
        in.pid = pid;
        in.port = ntohs(a.sin_port);
        in.token = "t" + std::to_string(pid);
        m_token = in.token;
        m_info = joinPath(project, std::string(live::kInfoFolder) + "/" + live::infoFileName(in.kind, pid));
        writeFile(m_info, live::infoJson(in));
        m_quit = false;
        m_thread = std::thread([this] { run(); });
    }
    void stop() {
        m_quit = true;
        if (m_thread.joinable()) m_thread.join();
        fs::remove(pathOf(m_info));
        shown.clear();
        m_owner.clear();
    }
    void forget() { // as 5 s without a request
        const std::lock_guard<std::mutex> lock(mutex);
        shown.clear();
        m_owner.clear();
    }
    void takeOver(const std::string& path) {
        const std::lock_guard<std::mutex> lock(mutex);
        m_owner[path] = "someone";
    }
    std::string text(const std::string& path) {
        const std::lock_guard<std::mutex> lock(mutex);
        return shown.contains(path) ? shown[path] : std::string();
    }
    size_t count(const std::string& part) {
        const std::lock_guard<std::mutex> lock(mutex);
        return static_cast<size_t>(std::count_if(requests.begin(), requests.end(), [&](const std::string& r) { return r.find(part) != std::string::npos; }));
    }

private:
    static std::string valueOf(const std::string& path, const std::string& key) {
        const size_t at = path.find(key + "=");
        if (at == std::string::npos) return {};
        std::string v = path.substr(at + key.size() + 1);
        v = v.substr(0, v.find('&'));
        for (size_t s; (s = v.find("%2F")) != std::string::npos;) v.replace(s, 3, "/");
        return v;
    }
    std::string answer(const std::string& path, const std::string& body, int& status) {
        const std::lock_guard<std::mutex> lock(mutex);
        requests.push_back(path);
        if (path == "api/hello") return "{\"services\":" + services + "}";
        const bool assets = path.rfind("assets/preview?", 0) == 0 && services.find("assets") != std::string::npos;
        if (!assets && path.rfind("effects/", 0) != 0) return status = 404, "{\"error\":\"not found\"}";
        const std::string key = valueOf(path, assets ? "path" : "name"), session = valueOf(path, "session");
        if (assets && !playing) return status = 503, "{\"ok\":false,\"error\":\"not playing\"}";
        if (path.find("keep=1") != std::string::npos) {
            if (m_owner[key] == session) return "{\"ok\":true}";
            return status = 409, m_owner[key].empty() ? "{\"ok\":false}" : "{\"ok\":false,\"taken\":true}";
        }
        if (body.find("bad") != std::string::npos) return status = 400, "{\"ok\":false,\"error\":\"line 2: bad\"}";
        if (body.empty()) shown.erase(key), m_owner.erase(key);
        else shown[key] = body, m_owner[key] = session;
        return "{\"ok\":true}";
    }
    void run() {
        using namespace live::detail;
        std::vector<SocketHandle> streams;
        int ticks = 0;
        while (!m_quit) {
            fd_set set;
            FD_ZERO(&set);
            FD_SET(m_socket, &set);
            timeval wait{0, 10000};
            if (select(static_cast<int>(m_socket) + 1, &set, nullptr, nullptr, &wait) > 0) {
                const SocketHandle s = accept(m_socket, nullptr, nullptr);
                if (s == kNoSocket) continue;
                setTimeout(s, 500);
                std::string in;
                char buffer[4096];
                size_t head = std::string::npos, length = 0;
                while (head == std::string::npos || in.size() < head + 4 + length) {
                    const auto n = recv(s, buffer, sizeof(buffer), 0);
                    if (n <= 0) break;
                    in.append(buffer, static_cast<size_t>(n));
                    head = in.find("\r\n\r\n");
                    const size_t at = in.find("Content-Length: ");
                    if (at != std::string::npos) length = static_cast<size_t>(std::atoi(in.c_str() + at + 16));
                }
                const size_t a = in.find("/" + m_token + "/");
                std::string path = a == std::string::npos ? std::string() : in.substr(a + m_token.size() + 2);
                path = path.substr(0, path.find(' '));
                if (path.rfind("api/events?topics=stats", 0) == 0) {
                    sendAll(s, "HTTP/1.1 200 OK\r\nContent-Type: text/event-stream\r\n\r\n: connected\n\n");
                    streams.push_back(s);
                    continue;
                }
                int status = 200;
                const std::string body = answer(path, head == std::string::npos ? std::string() : in.substr(head + 4), status);
                sendAll(s, "HTTP/1.1 " + std::to_string(status) + " X\r\n\r\n" + body);
                closeSocket(s);
            }
            for (const SocketHandle s : streams) sendAll(s, "event: stats\ndata: {\"n\":" + std::to_string(++ticks) + "}\n\n");
        }
        for (const SocketHandle s : streams) closeSocket(s);
        closeSocket(m_socket);
    }
    live::detail::SocketHandle m_socket = live::detail::kNoSocket;
    std::string m_token, m_info;
    std::map<std::string, std::string> m_owner; // session by path
    std::atomic<bool> m_quit{false};
    std::thread m_thread;
};

bool waitFor(const std::function<bool()>& done, int seconds = 10) {
    for (int i = 0; i < seconds * 100; ++i) {
        if (done()) return true;
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    return done();
}

void testPreview(const fs::path& root) {
    const std::string project = str(root / "preview project");
    FakeGame game;
    live::Preview preview;
    preview.want(project, {{"ui/menu.ui", "one"}, {"effects/a/b.fx", "fx"}}); // before there is a game
    game.start(project, 11);
    CHECK(waitFor([&] { return game.text("ui/menu.ui") == "one" && game.text("effects/a/b.fx") == "fx"; }));
    CHECK(waitFor([&] { return preview.report().games == 1; }) && preview.report().old == 0 && preview.report().error.empty());

    preview.want(project, {{"ui/menu.ui", "bad"}}); // refused: the one before stays; the effect goes back to its file
    CHECK(waitFor([&] { return preview.report().error == "ui/menu.ui: line 2: bad"; }) && game.text("ui/menu.ui") == "one");
    CHECK(game.text("effects/a/b.fx").empty());
    preview.want(project, {{"ui/menu.ui", "two"}});
    CHECK(waitFor([&] { return game.text("ui/menu.ui") == "two" && preview.report().error.empty(); }));

    // Kept without sending it again, and sent again when the game forgot it
    const size_t whole = game.count("session");
    CHECK(waitFor([&] { return game.count("keep=1") > 0; }) && game.count("session") - whole == game.count("keep=1"));
    game.forget();
    CHECK(waitFor([&] { return game.text("ui/menu.ui") == "two"; }));

    game.takeOver("ui/menu.ui"); // by another tool: no fight over it, until this one changes
    CHECK(waitFor([&] { return preview.report().taken == 1; }));
    preview.want(project, {{"ui/menu.ui", "three"}});
    CHECK(waitFor([&] { return game.text("ui/menu.ui") == "three" && preview.report().taken == 0; }));

    game.stop(); // the game starts again, as another process
    game.start(project, 12);
    CHECK(waitFor([&] { return game.text("ui/menu.ui") == "three"; }));
    preview.post("effects/play?name=x");
    CHECK(waitFor([&] { return game.count("effects/play?name=x") == 1; }));
    preview.stop();
    CHECK(game.text("ui/menu.ui").empty());
    game.stop();

    // An engine before the assets service shows effects alone; one with nobody to show a screen says so
    game.services = "[\"effects\"]";
    game.start(project, 13);
    preview.want(project, {{"effects/a/b.fx", "fx"}});
    CHECK(waitFor([&] { return game.text("a/b") == "fx" && preview.report().games == 1; }));
    preview.want(project, {{"ui/menu.ui", "one"}});
    CHECK(waitFor([&] { return preview.report().old == 1; }) && preview.report().games == 0);
    preview.stop();
    game.stop();
    game.services = "[\"assets\"]";
    game.playing = false;
    game.start(project, 14);
    preview.want(project, {{"ui/menu.ui", "one"}});
    CHECK(waitFor([&] { return preview.report().idle == 1; }));
    game.playing = true;
    CHECK(waitFor([&] { return game.text("ui/menu.ui") == "one"; }));
    preview.stop();
    game.stop();
}

void testEvents(const fs::path& root) {
    const std::string bytes = ": hi\n\nevent: a\ndata: 1\ndata: 2\r\n\r\nid: 7\ndata:x\n\nevent: none\n\ndata: cut";
    for (size_t piece = 1; piece <= bytes.size(); ++piece) {
        live::EventReader reader;
        std::vector<live::Event> out;
        for (size_t at = 0; at < bytes.size(); at += piece) reader.feed(std::string_view(bytes).substr(at, piece), out);
        CHECK(out.size() == 2 && out[0].topic == "a" && out[0].data == "1\n2" && out[1].topic == "message" && out[1].data == "x");
    }
    live::EventReader reader;
    std::vector<live::Event> out;
    reader.feed("data: " + std::string(live::EventReader::kMaxEvent + 100, 'x') + "\n\ndata: y\n\n", out);
    CHECK(out.size() == 1 && out[0].data == "y");

    const std::string project = str(root / "event project");
    live::EventStream stream;
    stream.follow(project, "game", {"stats"}); // before there is a game
    FakeGame game;
    game.start(project, 21);
    std::vector<live::Event> got;
    const auto some = [&] { return got = stream.take(), !got.empty(); };
    CHECK(waitFor(some) && got[0].topic == "stats" && got[0].data == "{\"n\":1}");
    live::Instance to;
    CHECK(stream.connected(&to) && to.pid == 21 && stream.connections() == 1);
    game.stop();
    CHECK(waitFor([&] { return !stream.connected(); }));
    stream.take();
    game.start(project, 22);
    CHECK(waitFor(some) && stream.connected(&to) && to.pid == 22 && stream.connections() == 2);
    stream.stop();
    CHECK(!stream.connected() && stream.take().empty());
    game.stop();
}

void testModules() {
    const ModuleList list = parseModuleList("installed\tcooldown\t0.1.0\t2\t1\thttps://example.com/c.git\r\n"
                                            "module\thealth\t-\t0.3.0\t0.8\tHealth\tDamage\tcombat\tme\thttps://example.com/h\n"
                                            "something new\n"
                                            "error\toffline");
    CHECK(list.installed.size() == 1 && list.installed[0].name == "cooldown" && list.installed[0].modified == 2 &&
          list.installed[0].pending == 1 && list.installed[0].source == "https://example.com/c.git");
    CHECK(list.registry.size() == 1 && list.registry[0].version.empty() && list.registry[0].latest == "0.3.0" &&
          list.registry[0].latestEngine == "0.8" && list.registry[0].repo == "https://example.com/h");
    CHECK(list.error == "offline");
    CHECK(list.installed[0].type.empty() && list.registry[0].icon.empty()); // older engine: no later columns

    const ModuleList full = parseModuleList("installed\taudio\t0.1.2\t0\t0\tengine audio\tengine\taudio\tSound\tengine audio\taudio\n"
                                            "module\tcooldown\t0.1.0\t0.1.0\t0.5\tCooldowns\tTimers\tgameplay timer\tme\thttps://example.com/c\ttimer\n");
    CHECK(full.installed.size() == 1 && full.installed[0].type == "engine" && full.installed[0].summary == "Sound" &&
          full.installed[0].tags == "engine audio" && full.installed[0].icon == "audio");
    CHECK(full.registry.size() == 1 && full.registry[0].icon == "timer");
    CHECK(moduleIconKeyword("timer", "gameplay", "x") == "timer" && moduleIconKeyword("nope", "engine ui", "x") == "ui" &&
          moduleIconKeyword("", "engine", "online-steam") == "online" && moduleIconKeyword("", "", "zzz").empty());
    CHECK(hasTag("gameplay timer ui", "timer") && hasTag("ui", "ui") && !hasTag("gameplay timers", "timer") && !hasTag("", "ui"));
}


// The scene text a tool's writer produces (MkRender writeScene): header lines, then entity blocks, "field" lines last
const char* const kScene =
    "# MealKit scene\n@format scene 5\n\n"
    "sun 0.4 0.8 0.3\nsunColor 1 0.95 0.85\nsky 0.18 0.36 0.85\ngroundColor 0.2 0.17 0.14\nfog 0.55 0.7 0.95 0.003\n"
    "post toneMapping true\npost exposure 0\npost lut \n"
    "\nentity\nid 1\nname Floor\nkind solid\nposition 0 0 0\nrotation 0 0 0 1\nscale 10 1 10\ncolor FFC8C8C8\nflags 0\nend\n"
    "\nentity\nid 2\nname Crate\nkind solid\nparent 1\nfolder Props\nposition 1 2 3\nrotation 0 0 0 1\nscale 1 1 1\nmodel crate.glb\ncolor FFFFFFFF\nflags 0\n"
    "field mass 2\nfield tag \nend\n"
    "\nentity\nid 5\nname Lamp\nkind point_light\nposition 0 4 0\nrotation 0 0 0 1\nscale 1 1 1\ncolor FFFFFFFF\nflags 0\nend\n";

void testCoedit() {
    using namespace coedit;
    Doc doc;
    std::string error;
    CHECK(doc.parse(kScene, error));
    CHECK(doc.text() == kScene); // byte for byte
    CHECK(doc.entityCount() == 3 && doc.has(2) && !doc.has(3) && doc.value(2, "position") == "1 2 3" && doc.value(0, "post exposure") == "0");
    CHECK(doc.hasLine(2, "field tag") && doc.value(2, "field tag").empty() && !doc.hasLine(1, "parent"));
    CHECK(!doc.parse("hello\n", error) && !error.empty());
    CHECK(!doc.parse("@format scene 5\nentity\nid 1\n", error));

    // Ops as text
    const Op odd{OpType::Set, 2, "field note", "a\tb\nc\\d\r"};
    Op back;
    CHECK(parseOp(opText(odd), back, error) && back == odd);
    CHECK(opText({OpType::Set, 0, "sun", "1 2 3"}) == "set\tenv\tsun\t1 2 3");
    std::vector<Op> ops = {odd, {OpType::Unset, 2, "folder", {}, 0}, {OpType::Create, 9, {}, "entity\nid 9\nend\n", 1}, {OpType::Delete, 5, {}, {}, 0}, {OpType::Move, 2, {}, {}, 1}};
    std::vector<Op> parsed;
    CHECK(parseOps("# comment\n" + opsText(ops) + "\n", parsed, error) && parsed == ops);
    CHECK(!parseOps("bogus\t1\n", parsed, error) && error.find("line 1") == 0);
    CHECK(!parseOp("set\tx\tkey\tv", back, error) && !parseOp("delete\t0", back, error));

    // Rules
    std::string why;
    Doc d = doc;
    CHECK(d.apply({OpType::Set, 2, "position", "4 5 6"}) && d.value(2, "position") == "4 5 6");
    CHECK(!d.apply({OpType::Set, 77, "position", "0 0 0"}, &why) && !why.empty());                // no such entity
    CHECK(!d.apply({OpType::Set, 1, "parent", "2"}, &why));                                        // cycle: 2 is a child of 1
    CHECK(!d.apply({OpType::Set, 2, "parent", "2"}) && !d.apply({OpType::Set, 2, "parent", "40"})); // itself, missing
    CHECK(d.apply({OpType::Set, 5, "parent", "2"}) && d.value(5, "parent") == "2");
    CHECK(d.apply({OpType::Set, 5, "parent", "0"}) && !d.hasLine(5, "parent"));
    CHECK(d.apply({OpType::Set, 5, "model", "lamp.glb"}) && d.entityText(5).find("model lamp.glb\ncolor") != std::string::npos); // kept in the writer's order
    CHECK(d.apply({OpType::Set, 5, "field range", "8"}) && d.apply({OpType::Set, 5, "field range", "9"}) && d.value(5, "field range") == "9");
    CHECK(d.apply({OpType::Unset, 5, "field range", {}}) && !d.hasLine(5, "field range"));
    // A field line comes back where it was: before = N puts it in front of the N-th field line
    CHECK(d.apply({OpType::Set, 2, "field first", "1", 1}) && d.apply({OpType::Set, 2, "field mid", "2", 2}) && d.apply({OpType::Set, 2, "field far", "3", 99}));
    CHECK(d.entityText(2).find("flags 0\nfield first 1\nfield mid 2\nfield mass 2\nfield tag \nfield far 3\nend") != std::string::npos);
    CHECK(d.apply({OpType::Set, 2, "field first", "9", 3}) && d.value(2, "field first") == "9"); // there already: the value only
    CHECK(opText({OpType::Set, 2, "field x", "v", 4}) == "set\t2\tfield x\tv\t4" && parseOp("set\t2\tfield x\tv\t4", back, error) && back.before == 4);
    CHECK(!d.apply({OpType::Unset, 5, "position", {}}) && !d.apply({OpType::Set, 5, "id", "9"}) && !d.apply({OpType::Set, 5, "bogus", "1"}));
    CHECK(d.apply({OpType::Set, 0, "hdri", "sky.hdr"}) && d.apply({OpType::Set, 0, "hdriIntensity", "1"}) && d.apply({OpType::Set, 0, "hdriRotation", "0"}));
    CHECK(d.text().find("fog 0.55 0.7 0.95 0.003\nhdri sky.hdr\nhdriIntensity 1\nhdriRotation 0\npost toneMapping") != std::string::npos);
    CHECK(d.apply({OpType::Unset, 0, "hdri", {}}) && !d.apply({OpType::Unset, 0, "sun", {}}));
    CHECK(d.text().find("hdri") == std::string::npos && !d.hasLine(0, "hdriIntensity")); // written only with hdri
    CHECK(!d.apply({OpType::Unset, 0, "hdriIntensity", {}}) && d.apply({OpType::Set, 0, "hdriRotation", "30"}));
    CHECK(d.apply({OpType::Set, 0, "hdri", "b.hdr"}) && d.value(0, "hdriIntensity") == "1" && d.value(0, "hdriRotation") == "30"); // defaults and the last value
    Doc fresh = doc; // the same state through a text that has no hdri
    CHECK(fresh.apply({OpType::Set, 0, "hdri", "c.hdr"}) && fresh.text().find("hdri c.hdr\nhdriIntensity 1\nhdriRotation 0\npost") != std::string::npos);

    // Scene format 6: a layer, the link to a prefab and its overrides stand between folder and position; an override line is only its name
    Doc p = doc;
    CHECK(p.apply({OpType::Set, 2, "override position", {}}) && p.apply({OpType::Set, 2, "prefab", "2 1 prefabs/my crate.prefab"}) && p.apply({OpType::Set, 2, "layer", "Set dressing"}));
    CHECK(p.apply({OpType::Set, 2, "override field:mass", {}}));
    CHECK(p.entityText(2).find("folder Props\nlayer Set dressing\nprefab 2 1 prefabs/my crate.prefab\noverride position\noverride field:mass\nposition ") != std::string::npos);
    CHECK(p.apply({OpType::Unset, 2, "override position", {}}) && p.apply({OpType::Set, 2, "override position", {}, 1}) && p.apply({OpType::Set, 2, "override color", {}, 99})); // back in its place; too far = last
    CHECK(p.entityText(2).find(".prefab\noverride position\noverride field:mass\noverride color\nposition ") != std::string::npos && p.apply({OpType::Unset, 2, "override color", {}}));
    CHECK(!p.apply({OpType::Set, 2, "override", {}}) && !p.apply({OpType::Set, 2, "override a b", {}}));
    Doc p2;
    CHECK(p2.parse(p.text(), error) && p2.text() == p.text() && p2.hasLine(2, "override field:mass"));
    for (const char* key : {"override position", "override field:mass", "prefab", "layer"}) CHECK(p.apply({OpType::Unset, 2, key, {}}));
    CHECK(p.text() == doc.text());

    // Create, Delete (children go to the top level), Move
    Doc c = doc;
    CHECK(c.apply({OpType::Create, 3, {}, "entity\nid 3\nname New\nkind solid\nparent 99\nposition 0 0 0\nrotation 0 0 0 1\nscale 1 1 1\ncolor FFFFFFFF\nflags 0\nend\n", 2}));
    CHECK((c.ids() == std::vector<uint32_t>{1, 3, 2, 5}) && !c.hasLine(3, "parent")); // before 2; the parent that isn't there is left out
    CHECK(!c.apply({OpType::Create, 3, {}, "entity\nid 3\nend\n", 0}) && !c.apply({OpType::Create, 0, {}, "entity\nend\n", 0})); // taken, id 0
    CHECK(!c.apply({OpType::Create, 8, {}, "id 8\n", 0}));                                       // no entity block
    CHECK(c.apply({OpType::Create, 8, {}, "entity\nname Tail\nend\n", 777}) && c.ids().back() == 8 && c.nextId(5) == 8 && c.nextId(8) == 0);
    CHECK(!c.apply({OpType::Delete, 1, {}, ""}, &why) && why.find("children") != std::string::npos); // 2 is its child
    CHECK(c.apply({OpType::Unset, 2, "parent", {}, 0}) && c.apply({OpType::Delete, 1, {}, ""}) && !c.has(1) && !c.hasLine(2, "parent"));
    CHECK(!c.apply({OpType::Delete, 1, {}, ""}));
    CHECK(c.apply({OpType::Move, 5, {}, "", 3}) && c.ids().front() == 5);
    CHECK(c.apply({OpType::Move, 5, {}, "", 0}) && c.ids().back() == 5 && !c.apply({OpType::Move, 5, {}, "", 123}) && !c.apply({OpType::Move, 123, {}, "", 0}));

    // The inverse of a Delete is a Create of its text in front of the next entity (what an undo sends)
    Doc u = doc;
    const std::string block = u.entityText(2);
    const uint32_t next = u.nextId(2);
    CHECK(next == 5 && u.apply({OpType::Delete, 2, {}, "", 0}));
    CHECK(u.apply({OpType::Create, 2, {}, block, next}));
    CHECK(u.text().find("parent 1\nfolder Props") != std::string::npos); // the child's parent line came back with the block
    CHECK(u.text() == doc.text());

    // Converging: the same ops in the same order give the same text, and the text reads back the same
    Doc a = doc, b = doc;
    for (const Op& op : {Op{OpType::Set, 1, "scale", "2 2 2", 0}, Op{OpType::Delete, 2, {}, "", 0}, Op{OpType::Set, 2, "scale", "9 9 9", 0}, Op{OpType::Set, 5, "name", "Lamp 2", 0}}) {
        a.apply(op);
        b.apply(op);
    }
    Doc again;
    CHECK(a.text() == b.text() && again.parse(a.text(), error) && again.text() == a.text());
    CHECK(a.difference(b).empty() && !a.difference(doc).empty() && a.difference(doc).find("entity 2: only in the second") != std::string::npos);
    Doc e1 = doc, e2 = doc;
    e2.apply({OpType::Set, 1, "position", "0 1 0", 0});
    CHECK(e1.difference(e2) == "entity 1 position: '0 0 0' | '0 1 0'\n");
}

// The ordering server with two editors that keep the scene as a Doc: random ops of every kind from both, delivered in random interleavings
void testCoeditSession() {
    using namespace coedit;
    Server server(kScene, "hash1");
    CHECK(server.valid());
    struct Editor {
        uint32_t peer = 0;
        Doc doc;
        IdPool ids;
        uint32_t cseq = 0;
        std::deque<std::string> inbox; // server -> editor, in order
        uint64_t applied = 0;
        uint32_t peers = 0;
        bool welcomed = false, rejected = false;
    };
    Editor a, b;
    a.peer = 1;
    b.peer = 2;
    const auto route = [&](const std::vector<Server::Out>& out) {
        for (const Server::Out& o : out) (o.peer == 1 ? a : b).inbox.push_back(o.line);
    };
    const auto deliver = [&](Editor& e) {
        const std::string line = e.inbox.front();
        e.inbox.pop_front();
        ServerEvent ev;
        std::string error;
        CHECK(parseServerLine(line, ev, error));
        switch (ev.kind) {
        case ServerEvent::Kind::Welcome:
            CHECK(e.doc.parse(ev.text, error));
            e.ids.add(ev.idStart, ev.idCount);
            e.applied = ev.seq;
            e.welcomed = true;
            e.peers = ev.peers;
            break;
        case ServerEvent::Kind::Reject: e.rejected = true; break;
        case ServerEvent::Kind::Op:
            CHECK(ev.seq == e.applied + 1); // numbers come in order, none missing
            e.applied = ev.seq;
            CHECK(e.doc.apply(ev.op) == ev.ok); // the same rules give the same verdict
            break;
        case ServerEvent::Kind::Ids: e.ids.add(ev.idStart, ev.idCount); break;
        case ServerEvent::Kind::Peers: e.peers = ev.peers; break;
        default: break;
        }
    };
    const auto drain = [&](Editor& e) {
        while (!e.inbox.empty()) deliver(e);
    };

    // A third editor with other kinds is turned away; the two with the same hash join
    CHECK(server.receive(9, helloLine("other", "x")).front().line.rfind("reject", 0) == 0 && server.participants() == 0);
    route(server.receive(1, helloLine("hash1", "A")));
    drain(a);
    route(server.receive(2, helloLine("hash1", "B")));
    drain(b);
    drain(a);
    CHECK(a.welcomed && b.welcomed && a.peers == 2 && b.peers == 2 && server.participants() == 2);
    CHECK(a.doc.text() == kScene && b.doc.text() == kScene);
    CHECK(a.ids.left() == 1000 && b.ids.left() == 1000);
    const uint32_t firstA = a.ids.take(), firstB = b.ids.take();
    CHECK(firstA >= 6 && firstB >= firstA + 1000); // after the highest id of the scene, blocks apart

    std::mt19937 rng(7);
    const auto pick = [&](size_t n) { return static_cast<size_t>(rng() % n); };
    const char* const keys[] = {"name", "position", "folder", "model", "color", "field mass", "field tag", "field a.b"};
    const auto randomOp = [&](Editor& e) {
        const std::vector<uint32_t> ids = e.doc.ids();
        const uint32_t id = ids.empty() ? 0 : ids[pick(ids.size())];
        Op op;
        switch (pick(9)) {
        case 0: // a block of new entities: the id comes from the editor's own range
        case 1: {
            const uint32_t fresh = e.ids.take();
            if (e.ids.left() < 50) route(server.receive(e.peer, idsLine()));
            op = {OpType::Create, fresh, {}, "entity\nid " + std::to_string(fresh) + "\nname N" + std::to_string(fresh) + "\nkind solid\nposition 1 2 3\nrotation 0 0 0 1\nscale 1 1 1\ncolor FFFFFFFF\nflags 0\nend\n", ids.empty() || pick(2) ? 0 : ids[pick(ids.size())]};
            break;
        }
        case 2: op = {OpType::Delete, id, {}, {}, 0}; break;
        case 3: op = {OpType::Set, id, "parent", std::to_string(ids.empty() ? 0 : ids[pick(ids.size())]), 0}; break;
        case 4: op = {OpType::Move, id, {}, {}, pick(2) ? 0 : ids[pick(ids.size())]}; break;
        case 5: op = {OpType::Unset, id, keys[pick(8)], {}, 0}; break;
        default: op = {OpType::Set, id, keys[pick(8)], std::to_string(rng() % 100) + " 1 1", 0}; break;
        }
        if (op.id == 0 && op.type != OpType::Create) op.type = OpType::Set, op.key = "sun", op.value = "1 1 1";
        route(server.receive(e.peer, opLine(++e.cseq, op)));
    };
    for (int sent = 0; sent < 2000;) { // 1000 ops each, in a random mix with the deliveries
        Editor& e = pick(2) ? a : b;
        if (pick(3) == 0 && !e.inbox.empty()) {
            deliver(e);
            continue;
        }
        randomOp(e);
        ++sent;
    }
    drain(a);
    drain(b);
    CHECK(server.seq() > 1900); // ids requests don't count
    CHECK(a.doc.text() == server.doc().text() && b.doc.text() == server.doc().text());
    CHECK(server.opsDropped() > 0); // the stale ops hit the rules
    Doc reread;
    std::string error;
    CHECK(reread.parse(server.doc().text(), error) && reread.text() == server.doc().text());

    // Somebody joining later gets the scene as it is, and leaving is told to the others
    route(server.receive(3, helloLine("hash1", "C")));
    CHECK(server.participants() == 3);
    route(server.disconnect(3));
    drain(a);
    CHECK(a.peers == 2 && server.participants() == 2);
}

// List elements (tile cells, path points), who is where, and a server that learns the editor version from the first editor
// Table and tuning files: TableDoc rules, text round trip, the server keeps them and hands them to a newcomer
void testCoeditTables() {
    using namespace coedit;
    const std::string table = "# MealKit table (BodyKind). x\n@format table 1\n\nrow normal\nspeedScale 1\nmovement Capsule\n\nrow light\nspeedScale 1.15\n";
    const std::string tuning = "# MealKit tuning (Tuning).\n@format tuning 1\nmoveSpeed 4.5\nname Big Boss\n";
    TableDoc t, g;
    std::string error;
    CHECK(t.parse(table, error) && g.parse(tuning, error));
    CHECK(t.text() == table);
    CHECK(g.text() == tuning);
    CHECK((t.rowIds() == std::vector<std::string>{"normal", "light"}));
    CHECK(g.value("", "name") == "Big Boss" && t.value("light", "speedScale") == "1.15");

    const auto op = [](const std::string& file, char how, const std::vector<std::string>& parts) {
        Op o;
        o.type = OpType::Table;
        o.key = file;
        o.how = std::string(1, how);
        o.value = how == 'r' || how == 'o' ? parts[0] : tableParts(parts);
        return o;
    };
    Op back;
    CHECK(parseOp(opText(op("tables/b.table", 's', {"normal", "speedScale", "2 3\tx"})), back, error) && back == op("tables/b.table", 's', {"normal", "speedScale", "2 3\tx"}));
    CHECK(!parseOp("table\tf\tz\tv", back, error));
    CHECK(t.apply(op("f", 's', {"normal", "speedScale", "2"})) && t.value("normal", "speedScale") == "2");
    CHECK(t.apply(op("f", 's', {"normal", "massScale", "0.5"})) && t.hasLine("normal", "massScale"));
    CHECK(!t.apply(op("f", 's', {"nobody", "a", "1"})) && !t.apply(op("f", 's', {"normal", "a b", "1"})) && !t.apply(op("f", 's', {"normal", "a", "1\n2"})));
    CHECK(t.apply(op("f", 'u', {"normal", "massScale"})) && !t.hasLine("normal", "massScale") && !t.apply(op("f", 'u', {"normal", "massScale"})));
    CHECK(t.apply(op("f", 'i', {"heavy", "light", "speedScale 0.8\nmovement Rigid"})));
    CHECK((t.rowIds() == std::vector<std::string>{"normal", "heavy", "light"}));
    CHECK(!t.apply(op("f", 'i', {"heavy", "", ""})) && !t.apply(op("f", 'i', {"bad id", "", ""})));
    CHECK(t.apply(op("f", 'm', {"normal", ""})) && (t.rowIds() == std::vector<std::string>{"heavy", "light", "normal"}));
    CHECK(!t.apply(op("f", 'm', {"normal", "nobody"})) && !t.apply(op("f", 'm', {"nobody", ""})));
    CHECK(t.apply(op("f", 'd', {"light"})) && !t.hasRow("light") && !t.apply(op("f", 'd', {"light"})));
    CHECK(g.apply(op("g", 's', {"", "moveSpeed", "6"})) && g.value("", "moveSpeed") == "6");
    CHECK(g.apply(op("g", 's', {"", "jump", "2"})) && g.text().find("jump 2") != std::string::npos);
    CHECK(g.apply(op("g", 'r', {tuning})) && g.text() == tuning);

    // the server: the first open makes the file, a second open is dropped, a newcomer gets the file as it is now
    Server server("# MealKit scene\n@format scene 5\n", "h");
    server.receive(1, helloLine("h", "a", {}, "a"));
    server.receive(2, helloLine("h", "b", {}, "b"));
    const auto reply = [&](uint32_t peer, uint32_t cseq, const Op& o) { // the op line the server answers its sender with
        for (const auto& out : server.receive(peer, opLine(cseq, o)))
            if (out.peer == peer) return out.line;
        return std::string();
    };
    const auto okOf = [](const std::string& line) {
        ServerEvent e;
        std::string err;
        return parseServerLine(line, e, err) && e.kind == ServerEvent::Kind::Op && e.ok;
    };
    CHECK(okOf(reply(1, 1, op("tables/b.table", 'o', {table}))));
    CHECK(!okOf(reply(2, 1, op("tables/b.table", 'o', {tuning})))); // already there: dropped
    CHECK(okOf(reply(2, 2, op("tables/b.table", 's', {"light", "speedScale", "9"}))));
    CHECK(okOf(reply(1, 2, op("tables/b.table", 'i', {"heavy", "", "speedScale 0.8"}))));
    CHECK(!okOf(reply(1, 3, op("tables/b.table", 's', {"nobody", "a", "1"}))));
    CHECK(!okOf(reply(1, 4, op("tables/nothing.table", 's', {"", "a", "1"})))); // never opened
    CHECK(okOf(reply(2, 3, op("game.tuning", 'o', {tuning}))));
    CHECK(server.tables().size() == 2);
    TableDoc mirror;
    mirror.parse(table, error);
    mirror.apply(op("f", 's', {"light", "speedScale", "9"}));
    mirror.apply(op("f", 'i', {"heavy", "", "speedScale 0.8"}));
    CHECK(server.tables().at("tables/b.table").text() == mirror.text());
    const auto out = server.receive(3, helloLine("h", "c", {}, "c"));
    size_t files = 0;
    for (const auto& o : out) {
        ServerEvent e;
        if (o.peer == 3 && parseServerLine(o.line, e, error) && e.kind == ServerEvent::Kind::Table) {
            ++files;
            if (e.name == "tables/b.table") CHECK(e.text == mirror.text());
            else CHECK(e.name == "game.tuning" && e.text == g.text());
        }
    }
    CHECK(files == 2);
}

// Asset ops (brush data): text round trip, kept by the server, handed to a newcomer after the welcome
void testCoeditAssets() {
    using namespace coedit;
    Op op;
    op.type = OpType::Asset;
    op.key = "terrain/a b.png";
    op.how = "h";
    op.value = "129 3 4 2 1 0001ffff";
    Op back;
    std::string error;
    CHECK(parseOp(opText(op), back, error) && back == op);
    CHECK(!parseOp("asset\tf\tz\tv", back, error)); // unknown how
    CHECK(!parseOp("asset\tf\thh\tv", back, error));
    Doc doc;
    CHECK(doc.parse("# MealKit scene\n@format scene 5\n", error));
    const std::string before = doc.text();
    CHECK(doc.apply(op) && doc.text() == before);

    Server server("# MealKit scene\n@format scene 5\n", "h");
    auto join = [&](uint32_t transport, const std::string& id) { return server.receive(transport, helloLine("h", "x", {}, id)); };
    join(1, "a");
    server.receive(1, opLine(1, op));
    Op erase = op;
    erase.how = "e";
    erase.value = "1 2 3";
    server.receive(1, opLine(2, erase));
    CHECK(server.painted().snapshot().size() == 2); // no base reader: the scatter op is kept as it is

    // A file outside the project: dropped by the server, and not taken from a server that lets it through
    for (const char* bad : {"../x.png", "/etc/x", "a/../../x", "a\\..\\x", "C:/x", "\\\\pc\\x", "a:b", "..", ".. /x", ""}) CHECK(!safeAssetPath(bad));
    for (const char* good : {"terrain/a b.png", "game.tuning", "tables/a..b.table", "./x"}) CHECK(safeAssetPath(good));
    Op outside = op;
    outside.key = "../../.bashrc";
    ServerEvent answer;
    const std::vector<Server::Out> dropped = server.receive(1, opLine(3, outside));
    CHECK(dropped.size() == 1 && parseServerLine(dropped[0].line, answer, error) && answer.kind == ServerEvent::Kind::Op && !answer.ok && answer.cseq == 3);
    CHECK(server.painted().snapshot().size() == 2);
    CHECK(parseServerLine("op\t9\t1\t1\t1\t" + escapeText(opText(outside)), answer, error) && !answer.ok);
    CHECK(!parseServerLine("asset\t" + escapeText(opText(outside)), answer, error));
    CHECK(!parseServerLine("table\t../x\ttext", answer, error));
    const auto out = join(2, "b");
    size_t assets = 0;
    bool welcomeFirst = !out.empty() && out[0].line.rfind("welcome", 0) == 0;
    for (const auto& o : out) {
        ServerEvent e;
        if (o.peer == 2 && parseServerLine(o.line, e, error) && e.kind == ServerEvent::Kind::Asset) {
            CHECK(assets == 0 ? e.op == op : e.op == erase);
            ++assets;
        }
    }
    CHECK(welcomeFirst && assets == 2);
}

coedit::Op paintOp(const std::string& file, const char* how, std::string value) { return {coedit::OpType::Asset, 0, file, std::move(value), 0, how}; }

std::string randomRect(std::mt19937& random, uint32_t size, int digits) {
    const uint32_t w = 1 + random() % 40, h = 1 + random() % 40, x = random() % (size - w + 1), z = random() % (size - h + 1);
    std::string out;
    for (uint32_t n : {size, x, z, w, h}) out += std::to_string(n) + " ";
    for (uint32_t i = 0; i < w * h * static_cast<uint32_t>(digits); ++i) out += "0123456789abcdef"[random() % 16];
    return out;
}

// The snapshot brings an editor with the files of the start to the same result as every stroke in order
void testCoeditPaint() {
    using namespace coedit;
    PaintImage height{150, {}}, splat{70, {}};
    std::vector<ScatterItem> items;
    std::mt19937 random(7);
    for (uint32_t i = 0; i < 150 * 150; ++i) height.samples.push_back(random() % 65536);
    for (uint32_t i = 0; i < 70 * 70; ++i) splat.samples.push_back(static_cast<uint32_t>(random()));
    const auto place = [&] { return static_cast<float>(random() % 100000) / 977.0f; };
    for (int i = 0; i < 3000; ++i) items.push_back({place(), place(), place(), place(), place()});
    const auto reader = [&](const std::string& file, char kind, PaintedFiles::Base& out) {
        if (file == "gone.scatter") return false;
        out.image = kind == 'h' ? height : splat;
        out.items = items;
        return true;
    };
    PaintedFiles host;
    host.setBaseReader(reader);
    host.add(paintOp("h.png", "k", "h " + paintHash(height)));
    host.add(paintOp("t.scatter", "k", "t " + paintHash(items)));
    PaintImage expected = height;
    for (int i = 0; i < 60; ++i) {
        const std::string rect = randomRect(random, 150, 4);
        host.add(paintOp("h.png", "h", rect));
        unsigned n[5];
        int at = 0;
        CHECK(std::sscanf(rect.c_str(), "%u %u %u %u %u %n", n, n + 1, n + 2, n + 3, n + 4, &at) == 5);
        for (unsigned k = 0; k < n[3] * n[4]; ++k)
            expected.samples[(n[2] + k / n[3]) * 150 + n[1] + k % n[3]] = static_cast<uint32_t>(std::stoul(rect.substr(static_cast<size_t>(at) + k * 4, 4), nullptr, 16));
        host.add(paintOp("s.png", "s", randomRect(random, 70, 8)));
    }
    PaintImage now;
    CHECK(host.image("h.png", 'h', now) && now.samples == expected.samples);
    // not valid: nothing changes (size, range, digits, length)
    for (const char* bad : {"149 0 0 1 1 ffff", "150 150 0 1 1 ffff", "150 0 0 1 1 FFFF", "150 0 0 2 1 ffff", "150 0 0 0 1 ", "150 0 0 1 ffff", "150 4294967295 0 2 1 ffffffff"})
        host.add(paintOp("h.png", "h", bad));
    CHECK(host.image("h.png", 'h', now) && now.samples == expected.samples);

    const auto scatter = [&](const char* how, const std::string& value) { host.add(paintOp("t.scatter", how, value)); };
    scatter("a", "1 2 3 4 5;6 7 8 9 10");
    std::vector<ScatterItem> list;
    CHECK(host.items("t.scatter", list) && list.size() == 3002 && list.back() == (ScatterItem{6, 7, 8, 9, 10}));
    scatter("t", "1");
    scatter("e", "50 50 20");
    CHECK(host.items("t.scatter", list) && list.size() < 3001 && list.back() == (ScatterItem{1, 2, 3, 4, 5}));
    const std::vector<ScatterItem> before = list;
    scatter("x", "0;2;5");
    CHECK(host.items("t.scatter", list) && list.size() == before.size() - 3 && list[0] == before[1] && list[1] == before[3]);
    std::string back;
    for (size_t i : {0, 2, 5}) back += (back.empty() ? "" : ";") + std::to_string(i) + " " + scatterOpItems(before, i, 1);
    scatter("r", back);
    CHECK(host.items("t.scatter", list) && list == before);
    scatter("r", std::to_string(before.size()) + " 1 1 1 1 1"); // at the end
    CHECK(host.items("t.scatter", list) && list.size() == before.size() + 1 && list.back() == (ScatterItem{1, 1, 1, 1, 1}));
    for (const auto& [how, value] : {std::pair("t", "99999"), std::pair("x", "3;3"), std::pair("x", "99999"), std::pair("r", "99999 1 1 1 1 1"), std::pair("a", "1 2 3"), std::pair("a", "nan 0 0 0 1"), std::pair("e", "0 0 -1")})
        scatter(how, value);
    CHECK(host.items("t.scatter", list) && list.size() == before.size() + 1);

    PaintedFiles newcomer;
    newcomer.setBaseReader(reader);
    for (const Op& op : host.snapshot()) {
        Op parsed;
        std::string error;
        CHECK(parseOp(opText(op), parsed, error) && parsed == op);
        newcomer.add(op);
    }
    PaintImage a, b;
    std::vector<ScatterItem> l;
    CHECK(host.image("h.png", 'h', a) && newcomer.image("h.png", 'h', b) && a.samples == b.samples);
    CHECK(host.image("s.png", 's', a) && newcomer.image("s.png", 's', b) && a.samples == b.samples && a.samples != splat.samples);
    CHECK(newcomer.items("t.scatter", l) && l == list);
    CHECK(host.snapshot().front().how == "k"); // the start hash stays, so a newcomer with another file is told
    host.saved("h.png", 'h');
    CHECK(host.snapshot().front().how == "h");

    // A layer this side doesn't have: every stroke, in order, until it is cleared. One that is empty at the start is known without a file
    PaintedFiles other;
    other.setBaseReader(reader);
    other.add(paintOp("gone.scatter", "e", "1 2 3"));
    other.add(paintOp("gone.scatter", "a", "1 2 3 4 5"));
    CHECK(other.snapshot().size() == 2 && other.unresolved() == 2 && !other.items("gone.scatter", l) && other.files()[0].state == PaintedFiles::State::NoBase);
    for (size_t i = 0; i < PaintedFiles::kUnresolved; ++i) other.add(paintOp("gone.scatter", "a", "1 2 3 4 5"));
    CHECK(other.lost());
    other.add(paintOp("gone.scatter", "c", ""));
    CHECK(!other.lost() && !other.unresolved() && other.items("gone.scatter", l) && l.empty());
    PaintedFiles wrong;
    wrong.setBaseReader(reader);
    wrong.add(paintOp("t.scatter", "k", "t 0000000000000000"));
    wrong.add(paintOp("h.png", "k", "h 0000000000000000"));
    CHECK(wrong.files().size() == 2 && wrong.files()[0].state == PaintedFiles::State::OtherBase && wrong.files()[1].state == PaintedFiles::State::OtherBase);
    PaintedFiles empty;
    empty.add(paintOp("new.scatter", "k", "t " + paintHash(std::vector<ScatterItem>{})));
    empty.add(paintOp("new.scatter", "a", "1 2 3 4 5"));
    CHECK(empty.items("new.scatter", l) && l.size() == 1);

    // More strokes than were ever kept: newcomers still get in, with a short answer
    Server server("# MealKit scene\n@format scene 5\n", "h");
    std::string line;
    server.receive(1, helloLine("h", "x", {}, "a"));
    for (uint32_t i = 1; i <= 100001; ++i) server.receive(1, opLine(i, paintOp("h.png", "h", "150 " + std::to_string(i % 150) + " 7 1 1 00ff")));
    const std::vector<Server::Out> out = server.receive(2, helloLine("h", "y", {}, "b"));
    size_t assets = 0;
    for (const Server::Out& o : out) assets += o.peer == 2 && o.line.rfind("asset", 0) == 0 ? 1 : 0;
    CHECK(server.participants() == 2 && assets == 3); // one row over three tiles
}

// What the server without an editor writes
void testSessionFiles(const fs::path& root) {
    using namespace coedit;
    const std::string project = str(root / "coedit project"), assets = joinPath(project, "assets"), scene = joinPath(assets, "scenes/a.scene");
    PaintImage height{33, std::vector<uint32_t>(33 * 33, 1000)}, splat{32, std::vector<uint32_t>(32 * 32, 0x000000FFu)}, read;
    height.samples[1] = 0xABCD;
    splat.samples[2] = 0x11223344;
    CHECK(decodePaintPng(encodePaintPng(height, 'h'), 'h', read) && read.size == 33 && read.samples == height.samples);
    CHECK(decodePaintPng(encodePaintPng(splat, 's'), 's', read) && read.size == 32 && read.samples == splat.samples);
    CHECK(!decodePaintPng("no picture", 'h', read) && encodePaintPng({}, 'h').empty());
    CHECK(assetsFolderOf(scene) == assetsFolderOf(joinPath(assets, "x")) && pathOf(assetsFolderOf(scene)).filename() == "assets");
    const std::string sceneText = "# MealKit scene\n@format scene 5\n";
    const std::string layer = scatterFileText({{1, 2, 3, 0.5f, 1}, {4, 5, 6, 0, 2}});
    CHECK(writeFile(scene, sceneText) && writeFile(joinPath(assets, "terrain/h.png"), encodePaintPng(height, 'h')) &&
          writeFile(joinPath(assets, "terrain/s.png"), encodePaintPng(splat, 's')) && writeFile(joinPath(assets, "terrain/t.scatter"), layer));
    const auto run = [&](const std::string& save, std::vector<std::string>& problems) {
        auto server = std::make_unique<Server>(sceneText, "h");
        auto files = std::make_unique<SessionFiles>(assetsFolderOf(scene), save);
        server->painted().setBaseReader([f = files.get()](const std::string& file, char kind, PaintedFiles::Base& out) { return f->read(file, kind, out); });
        server->receive(1, helloLine("h", "x", {}, "a"));
        uint32_t n = 0;
        const auto send = [&](const Op& op) { server->receive(1, opLine(++n, op)); };
        const auto table = [&](const char* file, const char* how, const std::vector<std::string>& parts) { send({OpType::Table, 0, file, tableParts(parts), 0, how}); };
        send(paintOp("terrain/h.png", "h", "33 32 32 1 1 ffff"));
        send(paintOp("terrain/s.png", "s", "32 0 0 1 1 01020304"));
        send(paintOp("terrain/t.scatter", "x", "0"));
        send(paintOp("terrain/none.png", "h", "33 32 32 1 1 ffff"));
        send(paintOp("terrain/evil.exe", "c", ""));
        send({OpType::Table, 0, "tables/a.table", "@format table 1\nrow r\nhp 1\n", 0, "o"});
        send({OpType::Table, 0, "tables/only opened.table", "@format table 1\n", 0, "o"});
        table("tables/a.table", "s", {"r", "hp", "2"});
        CHECK(files->save(*server, problems));
        std::vector<std::string> again;
        CHECK(files->save(*server, again) && again.empty()); // said once
        return files->target();
    };
    std::vector<std::string> problems;
    const std::string copy = str(root / "copy.scene"); // not in a project: beside it, the project stays as it was
    CHECK(run(copy, problems) == copy + ".assets" && problems.size() == 2);
    std::string text;
    CHECK(readFile(joinPath(assets, "terrain/t.scatter"), text) && text == layer);
    CHECK(readFile(joinPath(copy + ".assets", "terrain/t.scatter"), text) && text == scatterFileText({{4, 5, 6, 0, 2}}));
    run(scene, problems);
    CHECK(readFile(joinPath(assets, "terrain/h.png"), text) && decodePaintPng(text, 'h', read) && read.samples[1] == 0xABCD && read.samples.back() == 0xFFFF);
    CHECK(readFile(joinPath(assets, "terrain/s.png"), text) && decodePaintPng(text, 's', read) && read.samples[0] == 0x01020304 && read.samples[2] == 0x11223344);
    CHECK(readFile(joinPath(assets, "terrain/t.scatter"), text) && text == scatterFileText({{4, 5, 6, 0, 2}}));
    CHECK(readFile(joinPath(assets, "tables/a.table"), text) && text.find("hp 2") != std::string::npos);
    CHECK(!pathExists(joinPath(assets, "tables/only opened.table")) && !pathExists(joinPath(assets, "terrain/evil.exe")) && !pathExists(joinPath(assets, "terrain/none.png")));
}

void testCoeditElems() {
    using namespace coedit;
    Doc d;
    std::string error;
    CHECK(d.parse(kScene, error));
    CHECK(d.apply({OpType::Set, 2, "field cells", "1 . 3 4", 0}));
    const auto elem = [](const char* how, uint32_t index, const char* value) { return Op{OpType::Elem, 2, "field cells", value, index, how}; };
    CHECK(d.apply(elem("s ", 1, "7")) && d.value(2, "field cells") == "1 7 3 4");
    CHECK(d.apply(elem("i ", 4, "9")) && d.value(2, "field cells") == "1 7 3 4 9");
    CHECK(d.apply(elem("d ", 0, "")) && d.value(2, "field cells") == "7 3 4 9");
    CHECK(!d.apply(elem("s ", 4, "1")) && !d.apply(elem("d ", 4, "")) && !d.apply(elem("i ", 6, "1")) && !d.apply(elem("x ", 0, "1")));
    CHECK(!d.apply({OpType::Elem, 99, "field cells", "1", 0, "s "}) && !d.apply({OpType::Elem, 2, "field nothing", "1", 0, "s "}) && !d.apply({OpType::Elem, 2, "name", "1", 0, "s "}));
    CHECK(d.apply({OpType::Set, 2, "field points", "0 0 0;1 1 1", 0}));
    CHECK(d.apply({OpType::Elem, 2, "field points", "2 2 2", 1, "i;"}) && d.value(2, "field points") == "0 0 0;2 2 2;1 1 1");
    // text form round trip
    for (const Op& op : {elem("s ", 3, "-"), Op{OpType::Elem, 2, "field points", "a\tb", 1, "d;"}}) {
        Op back;
        CHECK(parseOp(opText(op), back, error) && back == op);
    }
    Op bad;
    CHECK(!parseOp("elem\t2\tfield cells\tx \t0\t1", bad, error) && !parseOp("elem\t2\tfield cells\ts\t0\t1", bad, error));
    // two editors, different cells: both stay (the order is the server's)
    Server server(kScene, "", 1000);
    ServerEvent w;
    std::string err;
    for (const Server::Out& o : server.receive(1, helloLine("any", "A", "", "ca"))) parseServerLine(o.line, w, err);
    CHECK(server.valid());
    server.receive(1, opLine(1, {OpType::Set, 2, "field cells", "1 2 3", 0}));
    server.receive(1, opLine(2, elem("s ", 0, "9")));
    server.receive(1, opLine(3, elem("s ", 2, "8")));
    CHECK(server.doc().value(2, "field cells") == "9 2 8");
    // the first editor's hash decides; a different one is refused
    ServerEvent r;
    bool refused = false;
    for (const Server::Out& o : server.receive(2, helloLine("another", "B", "", "cb")))
        if (parseServerLine(o.line, r, err) && r.kind == ServerEvent::Kind::Reject) refused = true;
    CHECK(refused);
    // presence goes to the others, a newcomer is told where everybody is, a leaver is announced
    server.receive(1, presenceLine("3,5"));
    std::vector<Server::Out> out = server.receive(3, helloLine("any", "C", "", "cc"));
    bool told = false;
    for (const Server::Out& o : out)
        if (o.peer == 3 && parseServerLine(o.line, r, err) && r.kind == ServerEvent::Kind::Presence && r.name == "A" && r.text == "3,5") told = true;
    CHECK(told);
    out = server.receive(1, presenceLine("7"));
    CHECK(out.size() == 1 && out[0].peer == 3 && parseServerLine(out[0].line, r, err) && r.kind == ServerEvent::Kind::Presence && r.text == "7" && r.peer == w.peer);
    out = server.disconnect(1);
    bool left = false;
    for (const Server::Out& o : out)
        if (parseServerLine(o.line, r, err) && r.kind == ServerEvent::Kind::Presence && r.name.empty() && r.peer == w.peer) left = true;
    CHECK(left);
}

// Leaving and coming back: the editor gets the ops it missed, its own op that was already numbered is not numbered twice,
// a wrong token or a log that no longer reaches back is refused
void testCoeditResume() {
    using namespace coedit;
    Server server(kScene, "h", 1000, "secret");
    CHECK(server.valid());
    const auto first = [](const std::vector<Server::Out>& out, uint32_t peer, ServerEvent::Kind kind, ServerEvent& ev) {
        for (const Server::Out& o : out) {
            std::string error;
            if (o.peer == peer && parseServerLine(o.line, ev, error) && ev.kind == kind) return true;
        }
        return false;
    };
    ServerEvent ev;
    CHECK(first(server.receive(1, helloLine("h", "A", "wrong", "ca")), 1, ServerEvent::Kind::Reject, ev) && ev.text == "wrong room token");
    CHECK(server.participants() == 0);
    ServerEvent wa, wb;
    CHECK(first(server.receive(1, helloLine("h", "A", "secret", "ca")), 1, ServerEvent::Kind::Welcome, wa));
    CHECK(first(server.receive(2, helloLine("h", "B", "secret", "cb")), 2, ServerEvent::Kind::Welcome, wb) && wa.peer != wb.peer);
    // A sends two ops; the server numbers them; A's connection breaks before it reads the answers
    server.receive(1, opLine(1, {OpType::Set, 2, "position", "1 1 1", 0}));
    server.receive(1, opLine(2, {OpType::Set, 2, "name", "A", 0}));
    server.disconnect(1);
    CHECK(server.participants() == 1);
    server.receive(2, opLine(1, {OpType::Set, 2, "color", "FF0000FF", 0})); // B goes on meanwhile
    // A comes back (last op it saw: the welcome's seq) and sends everything unconfirmed again
    std::vector<Server::Out> back = server.receive(3, helloLine("h", "A", "secret", "ca", static_cast<int64_t>(wa.seq)));
    ServerEvent resumed;
    CHECK(first(back, 3, ServerEvent::Kind::Resumed, resumed) && resumed.peer == wa.peer && resumed.seq == server.seq() && resumed.peers == 2);
    size_t replayed = 0;
    for (const Server::Out& o : back) {
        std::string error;
        ServerEvent e;
        if (o.peer == 3 && parseServerLine(o.line, e, error) && e.kind == ServerEvent::Kind::Op) {
            ++replayed;
            CHECK(e.seq == wa.seq + replayed);
        }
    }
    CHECK(replayed == 3); // A's two ops (answers) and B's one
    const uint64_t before = server.seq();
    CHECK(server.receive(3, opLine(1, {OpType::Set, 2, "position", "1 1 1", 0})).empty()); // sent again: ignored
    CHECK(server.receive(3, opLine(2, {OpType::Set, 2, "name", "A", 0})).empty());
    CHECK(server.seq() == before);
    CHECK(!server.receive(3, opLine(3, {OpType::Set, 2, "name", "A3", 0})).empty() && server.seq() == before + 1); // a new one is numbered
    // not known, or the log does not reach back
    CHECK(first(server.receive(4, helloLine("h", "C", "secret", "cc", 0)), 4, ServerEvent::Kind::Reject, ev));
    Server small(kScene, "h", 1000);
    ServerEvent w;
    CHECK(first(small.receive(1, helloLine("h", "A", "", "ca")), 1, ServerEvent::Kind::Welcome, w));
    for (size_t i = 0; i < kLogOps + 10; ++i) small.receive(1, opLine(static_cast<uint32_t>(i + 1), {OpType::Set, 2, "position", std::to_string(i) + " 0 0", 0}));
    small.disconnect(1);
    CHECK(first(small.receive(2, helloLine("h", "A", "", "ca", 0)), 2, ServerEvent::Kind::Reject, ev)); // too old
    CHECK(first(small.receive(3, helloLine("h", "A", "", "ca", static_cast<int64_t>(small.seq() - 5))), 3, ServerEvent::Kind::Resumed, ev));
    // leaving with bye is final
    CHECK(first(small.receive(3, byeLine()), 99, ServerEvent::Kind::Peers, ev) == false);
    small.receive(3, byeLine());
    CHECK(first(small.receive(4, helloLine("h", "A", "", "ca", static_cast<int64_t>(small.seq()))), 4, ServerEvent::Kind::Reject, ev));
}

// The host's sockets: a guest with the token gets in and stays, everybody else is closed
void testCoeditHost() {
    using namespace coedit;
    CHECK(net::roomToken().size() == 12 && net::roomToken() != net::roomToken());
    const std::string token = net::roomToken();
    Server server("# MealKit scene\n@format scene 5\n", "h", 1000, token);
    net::Host host;
    std::string error;
    CHECK(host.listen(0, error));
    const auto until = [&](auto&& done) {
        for (int i = 0; i < 2000 && !done(); ++i) {
            host.poll(server);
            std::this_thread::sleep_for(std::chrono::milliseconds(2));
        }
        return done();
    };
    net::Connection guest, guesser, flood;
    std::vector<std::string> heard;
    CHECK(guest.connect("127.0.0.1", host.port(), 1000, error));
    guest.send(helloLine("h", "A", token, "ca"));
    CHECK(until([&] {
        for (std::string& line : guest.poll()) heard.push_back(std::move(line));
        return !heard.empty();
    }));
    CHECK(!heard.empty() && heard[0].rfind("welcome", 0) == 0 && server.participants() == 1);

    heard.clear();
    CHECK(guesser.connect("127.0.0.1", host.port(), 1000, error));
    guesser.send(helloLine("h", "B", "000000", "cb"));
    guesser.send(helloLine("h", "B", token, "cb")); // a second try on the same connection isn't read
    CHECK(until([&] {
        for (std::string& line : guesser.poll()) heard.push_back(std::move(line));
        return !guesser.open();
    }));
    CHECK(heard.size() == 1 && heard[0].rfind("reject", 0) == 0 && server.participants() == 1);

    CHECK(flood.connect("127.0.0.1", host.port(), 1000, error));
    flood.send(std::string(4 * net::Host::kHelloLine, 'x'));
    CHECK(until([&] {
        flood.poll();
        return !flood.open();
    }));

    std::vector<net::Connection> many(net::Host::kWaiting + 8);
    for (net::Connection& c : many) c.connect("127.0.0.1", host.port(), 1000, error), host.poll(server);
    CHECK(host.connections() <= net::Host::kWaiting + 1);
    CHECK(until([&] {
        guest.poll();
        return host.connections() == net::Host::kWaiting + 1;
    }));
    CHECK(guest.open() && server.participants() == 1);
    guest.send(byeLine());
    CHECK(until([&] { return server.participants() == 0; }));

    // Wrong tokens one after another: the last one is told, then this address is closed without an answer, the right token too
    host.close();
    CHECK(host.listen(0, error));
    const auto answerTo = [&](const std::string& withToken) {
        net::Connection c;
        std::vector<std::string> lines;
        CHECK(c.connect("127.0.0.1", host.port(), 1000, error));
        c.send(helloLine("h", "B", withToken, "cb"));
        CHECK(until([&] {
            for (std::string& line : c.poll()) lines.push_back(std::move(line));
            return !lines.empty() || !c.open();
        }));
        return lines.empty() ? std::string() : lines[0];
    };
    for (int i = 1; i < net::Host::kWrongTokens; ++i) CHECK(answerTo("0") == "reject\twrong room token");
    CHECK(answerTo("0").find("wait a minute") != std::string::npos);
    CHECK(answerTo(token).empty() && server.participants() == 0);
}

// Lines that arrive while a line is being sent are not lost
void testCoeditNetBothWays() {
    using namespace coedit;
    net::Listener listener;
    std::string error;
    CHECK(listener.listen(0, error));
    net::Connection a, b;
    CHECK(a.connect("127.0.0.1", listener.port(), 1000, error));
    std::vector<net::Connection> got;
    for (int i = 0; i < 200 && got.empty(); ++i) {
        got = listener.accept();
        std::this_thread::sleep_for(std::chrono::milliseconds(2));
    }
    CHECK(got.size() == 1);
    if (got.size() != 1) return;
    b = std::move(got[0]);
    size_t heardA = 0, heardB = 0;
    for (int i = 0; i < 2000; ++i) {
        a.send("from a " + std::to_string(i));
        b.send("from b " + std::to_string(i));
        if (i % 7 == 0) {
            heardA += a.poll().size();
            heardB += b.poll().size();
        }
    }
    for (int i = 0; i < 500 && (heardA < 2000 || heardB < 2000); ++i) {
        heardA += a.poll().size();
        heardB += b.poll().size();
        std::this_thread::sleep_for(std::chrono::milliseconds(2));
    }
    CHECK(heardA == 2000 && heardB == 2000);
}

// The server and two editors over real sockets on this computer: a scene bigger than a socket buffer comes through, an op goes round in well under a second
void testCoeditNet() {
    using namespace coedit;
    std::string bigScene = kScene;
    for (int i = 0; i < 4000; ++i)
        bigScene += "\nentity\nid " + std::to_string(100 + i) + "\nname Filler " + std::to_string(i) + "\nkind solid\nposition 1 2 3\nrotation 0 0 0 1\nscale 1 1 1\ncolor FFFFFFFF\nflags 0\nfield pad 0123456789012345678901234567890123456789\nend\n";
    Server server(bigScene, "h");
    CHECK(server.valid());
    net::Listener listener;
    std::string error;
    CHECK(listener.listen(0, error) && listener.port() != 0);
    net::Connection a, b;
    CHECK(a.connect("127.0.0.1", listener.port(), 1000, error));
    CHECK(b.connect("localhost", listener.port(), 1000, error));
    net::Connection none;
    CHECK(!none.connect("127.0.0.1", 1, 300, error) && !error.empty()); // nobody there
    CHECK(!none.connect("not an address", 1, 300, error));
    std::map<uint32_t, net::Connection> peers;
    uint32_t nextPeer = 1;
    const auto serve = [&]() { // one round of the host's work
        for (net::Connection& c : listener.accept()) peers[nextPeer++] = std::move(c);
        for (auto it = peers.begin(); it != peers.end();) {
            for (const std::string& line : it->second.poll())
                for (const Server::Out& o : server.receive(it->first, line))
                    if (auto to = peers.find(o.peer); to != peers.end()) to->second.send(o.line);
            if (!it->second.open()) {
                for (const Server::Out& o : server.disconnect(it->first))
                    if (auto to = peers.find(o.peer); to != peers.end()) to->second.send(o.line);
                it = peers.erase(it);
            } else {
                ++it;
            }
        }
    };
    struct Side {
        explicit Side(net::Connection& l) : link(l) {}
        net::Connection& link;
        Doc doc;
        uint64_t seq = 0;
        bool joined = false;
        std::chrono::steady_clock::time_point seen{};
    };
    Side sa(a), sb(b);
    const auto step = [&](Side& s) {
        for (const std::string& line : s.link.poll()) {
            ServerEvent ev;
            std::string err;
            CHECK(parseServerLine(line, ev, err));
            if (ev.kind == ServerEvent::Kind::Welcome) {
                CHECK(s.doc.parse(ev.text, err));
                s.joined = true;
            } else if (ev.kind == ServerEvent::Kind::Op) {
                s.doc.apply(ev.op);
                s.seq = ev.seq;
                s.seen = std::chrono::steady_clock::now();
            }
        }
    };
    const auto spin = [&](auto&& done) {
        const auto start = std::chrono::steady_clock::now();
        while (!done() && std::chrono::steady_clock::now() - start < std::chrono::seconds(5)) {
            serve();
            step(sa);
            step(sb);
        }
        return done();
    };
    a.send(helloLine("h", "A"));
    b.send(helloLine("h", "B"));
    CHECK(spin([&] { return sa.joined && sb.joined; }));
    CHECK(sa.doc.entityCount() == 4003 && sb.doc.text() == sa.doc.text() && sa.doc.text() == server.doc().text());
    const auto sent = std::chrono::steady_clock::now();
    a.send(opLine(1, {OpType::Set, 2, "position", "5 5 5", 0}));
    CHECK(spin([&] { return sa.seq == 1 && sb.seq == 1; }));
    const double ms = std::chrono::duration<double, std::milli>(sb.seen - sent).count();
    CHECK(ms < 500 && sb.doc.value(2, "position") == "5 5 5" && sa.doc.text() == sb.doc.text());
    std::printf("  op from one editor seen by the other after %.1f ms\n", ms);
    b.close();
    CHECK(spin([&] { return server.participants() == 1; }));
}

bool startsWithText(const std::string& text, const std::string& start) { return text.compare(0, start.size(), start) == 0; }

void testReferences(const fs::path& root) {
    const fs::path project = root / "references" / "game";
    const std::string folder = str(project);
    const auto put = [&](const std::string& file, const std::string& text) { CHECK(writeFile(joinPath(folder, file), text)); };
    const auto get = [&](const std::string& file) {
        std::string text;
        return readFile(joinPath(folder, file), text) ? text : std::string("(none)");
    };
    const auto rename = [&](const std::string& from, const std::string& to, bool anyway = false) { return applyRename(planRename(folder, from, to), anyway); };
    const auto undo = [&] { return undoRename(folder); };
    const auto count = [&](const std::string& asset, AssetUse::Kind kind) {
        const std::vector<AssetUse> uses = assetUses(folder, asset);
        return std::count_if(uses.begin(), uses.end(), [&](const AssetUse& u) { return u.kind == kind; });
    };
    using Kind = AssetUse::Kind;

    put("mealkit.project", "@format project 1\nname One\nscene scenes/a.scene\nlanguage ko\npackInclude models/props models/tree.glb\nwebChunks models/props/* sounds\n");
    put("assets/models/tree.glb", "x");
    put("assets/models/tree.glb.txt", "models/tree.glb.txt");
    put("assets/models/props/crate.glb", "x");
    put("assets/models/props/old/barrel.glb", "x");
    const std::string scene = "\xEF\xBB\xBF# models/tree.glb stands here\r\nmodel models/tree.glb\r\nmodel models/tree.glb.old\r\nmodel xmodels/tree.glb\r\nfield model models\\props\\crate.glb\r\n"
                              "field look.hitEffect spark\r\nfield word spark\r\nname spark\r\n";
    put("assets/scenes/a.scene", scene);
    put("assets/tables/things.table", "row spark\nmodel models/tree.glb\neffect spark\nother sparks\n");
    put("assets/effects/spark.fx", "count 1\ntexture textures/dot.png\nshader rings\n");
    put("assets/effects/fire/big.fx", "base spark\n  sound spark\n");
    put("assets/game.feedback", "reaction Hit\n  sound spark\n  effect spark\n  decal textures/dot.png\n");
    put("assets/cutscenes/meet.cutscene", "@format cutscene 2\nactor spark models/props/crate.glb\nsound 1 spark\neffect 2 spark for 3 at spark\n");
    put("assets/shaders/rings.particle.hlsl", "#include \"noise.hlsl\"\n");
    put("assets/shaders/noise.hlsl", "// textures/dot.png\n//@param data dot textures/dot.png\n");
    put("assets/textures/dot.png", "x");
    put("assets/sounds/hit one.wav", "x");
    put("assets/sounds/a.wav", "x");
    put("assets/sounds.events", "event spark\nclips sounds/a.wav voices/guard/hurt.wav\nclip 1 sounds/hit one.wav\n");
    put("assets/ui/shop/item.ui", "board item 1 1\ntext t\n  font Body\nuse c ui/components/c.ui\n");
    put("assets/ui/shop/item.big.ui", "board item 1 1\n");
    put("assets/ui/components/c.ui", "param x\n");
    put("assets/ui/theme.ui", "style title font Body size 3\nfont small Body\n");
    put("assets/fonts/Body.ttf", "x");
    put("assets/strings/ko.txt", "a = models/tree.glb\n");
    put("view/Hud.cpp", "#include \"ui/shop/item.ui.h\"\n// ui/shop/item.ui: the shop\nopen(\"ui/shop/item.ui\"); play(\"spark\"); load(\"models/props/\" + name);\n");
    put("tests/a.scenario", "scene ../assets/scenes/a.scene\n");
    put("build/x.txt", "models/tree.glb\n");
    put("NOTES.md", "See `assets/models/tree.glb`, models/tree.glb.\nmodels/tree.glb\xEB\xA5\xBC\n");
    put("art/ui/samples/shop_item.values", "a = 1\n");
    put("art/ui/samples/shop_item.ShopVm@ko.values", "a = 1\n");
    put("art/ui/samples/shop_item.big.values", "a = 1\n");

    // Finding
    CHECK(count("models/tree.glb", Kind::Path) == 4 && count("models/tree.glb", Kind::Comment) == 4 && count("assets/models/tree.glb", Kind::Path) == 4);
    CHECK(count("effects/spark.fx", Kind::Name) == 5 && count("effects/spark.fx", Kind::Maybe) == 2 && count("effects/spark.fx", Kind::Path) == 0);
    CHECK(count("fonts/Body.ttf", Kind::Name) == 3);
    CHECK(count("sounds/hit one.wav", Kind::Path) == 1);
    CHECK(count("models/props", Kind::Path) == 4 && count("models/props", Kind::Maybe) == 1); // the scene, two settings; the code puts a path together
    CHECK(count("models/gone.glb", Kind::Path) == 0);
    for (const AssetUse& u : assetUses(folder, "models/tree.glb"))
        if (u.file == "assets/tables/things.table") CHECK(u.line == 2 && u.text == "model models/tree.glb" && u.asset == "models/tree.glb" && u.byHand.empty());
    CHECK((assetsNamedBy(folder, "effects/spark.fx") == std::vector<std::string>{"shaders/rings.particle.hlsl", "textures/dot.png"}));
    CHECK((assetsNamedBy(folder, "effects/fire/big.fx") == std::vector<std::string>{"effects/spark.fx"}));
    CHECK((assetsNamedBy(folder, "ui/shop/item.ui") == std::vector<std::string>{"fonts/Body.ttf", "ui/components/c.ui"}));
    CHECK(assetsNamedBy(folder, "models/gone.glb").empty());
    { // an avatar is a .glb by another name: what its JSON names is found
        std::string json = R"({"extras":{"mealkit_surface":"models/tree.glb"},"images":[{"uri":"tree.glb"}]})";
        while (json.size() % 4) json += ' ';
        const auto number = [](size_t v) { const unsigned n = static_cast<unsigned>(v); return std::string(reinterpret_cast<const char*>(&n), 4); };
        put("assets/models/hero.vrm", "glTF" + number(2) + number(20 + json.size()) + number(json.size()) + "JSON" + json);
        CHECK(assetsNamedBy(folder, "models/hero.vrm") == std::vector<std::string>{"models/tree.glb"});
        std::filesystem::remove(joinPath(folder, "assets/models/hero.vrm"));
    }

    // A path, everywhere, with line ends and the BOM as they were
    AssetRename plan = planRename(folder, "models/tree.glb", "models/nature/oak.glb");
    CHECK(plan.error.empty() && plan.moves.size() == 1 && plan.left().empty() && plan.places() == 8 && pathExists(joinPath(folder, "assets/models/tree.glb")));
    CHECK(applyRename(plan).empty() && get("assets/models/nature/oak.glb") == "x" && get("assets/models/tree.glb") == "(none)");
    CHECK(startsWithText(get("assets/scenes/a.scene"), "\xEF\xBB\xBF# models/nature/oak.glb stands here\r\nmodel models/nature/oak.glb\r\nmodel models/tree.glb.old\r\nmodel xmodels/tree.glb\r\n"));
    CHECK(get("NOTES.md") == "See `assets/models/nature/oak.glb`, models/nature/oak.glb.\nmodels/nature/oak.glb\xEB\xA5\xBC\n" && get("build/x.txt") == "models/tree.glb\n");
    CHECK(get("assets/models/tree.glb.txt") == "models/tree.glb.txt");
    CHECK(!applyRename(plan).empty()); // the plan is old now
    AssetRename done;
    CHECK(undoRename(folder, &done, true).empty() && done.from == "models/tree.glb" && done.to == "models/nature/oak.glb" && get("assets/models/tree.glb") == "(none)");
    CHECK(undo().empty() && get("assets/scenes/a.scene") == scene && get("assets/models/tree.glb") == "x" && !pathExists(joinPath(folder, "assets/models/nature")));
    CHECK(!undo().empty());

    // Undo keeps what was written since, and a plan what was written before it
    CHECK(rename("models/tree.glb", "models/oak.glb").empty());
    const std::string table = get("assets/tables/things.table");
    put("assets/tables/things.table", table + "x 1\n");
    CHECK(!undo().empty() && get("assets/models/oak.glb") == "x");
    put("assets/tables/things.table", table);
    CHECK(undo().empty() && get("assets/models/tree.glb") == "x");
    plan = planRename(folder, "models/tree.glb", "models/oak.glb");
    put("tests/a.scenario", "scene ../assets/scenes/a.scene\n#\n"); // not in the plan
    put("assets/tables/things.table", get("assets/tables/things.table") + "y 1\n");
    CHECK(!applyRename(plan).empty() && get("assets/models/tree.glb") == "x");

    // A short name: what may mean something else stays
    CHECK(rename("effects/spark.fx", "effects/fire/glow.fx").empty());
    CHECK(get("assets/effects/fire/big.fx") == "base fire/glow\n  sound spark\n" && get("assets/game.feedback") == "reaction Hit\n  sound spark\n  effect fire/glow\n  decal textures/dot.png\n");
    CHECK(startsWithText(get("assets/tables/things.table"), "row spark\nmodel models/tree.glb\neffect fire/glow\nother sparks\n"));
    CHECK(get("assets/scenes/a.scene").find("hitEffect fire/glow\r\nfield word spark\r\nname spark") != std::string::npos && get("view/Hud.cpp").find("play(\"spark\")") != std::string::npos);
    CHECK(undo().empty() && get("assets/effects/spark.fx") != "(none)" && pathExists(joinPath(folder, "assets/effects/fire/big.fx")));
    CHECK(rename("fonts/Body.ttf", "fonts/Text.ttf").empty() && get("assets/ui/theme.ui") == "style title font Text size 3\nfont small Text\n" && undo().empty());
    CHECK(rename("shaders/rings.particle.hlsl", "shaders/circles.particle.hlsl").empty() && get("assets/effects/spark.fx").find("shader circles\n") != std::string::npos && undo().empty());
    CHECK(rename("textures/dot.png", "textures/fx/dot.png").empty() && get("assets/shaders/noise.hlsl") == "// textures/fx/dot.png\n//@param data dot textures/fx/dot.png\n" && undo().empty());
    CHECK(rename("shaders/noise.hlsl", "shaders/lib/noise.hlsl").empty() && get("assets/shaders/rings.particle.hlsl") == "#include \"lib/noise.hlsl\"\n" && undo().empty());
    CHECK(rename("strings/ko.txt", "strings/ko-KR.txt").empty() && get("mealkit.project").find("language ko-KR\n") != std::string::npos && undo().empty());

    // A folder, with the settings that name it
    // Import settings go with their file
    put("assets/models/cup.glb", "x");
    put("assets/models/cup.glb.import", "@format import 1\nscale 2\n");
    CHECK(rename("models/cup.glb", "models/mug.glb").empty() && get("assets/models/mug.glb.import") == "@format import 1\nscale 2\n" &&
          get("assets/models/cup.glb.import") == "(none)" && undo().empty() && get("assets/models/cup.glb.import") != "(none)");
    CHECK(rename("models/props", "models/things").empty() && get("assets/models/things/old/barrel.glb") == "x" && !pathExists(joinPath(folder, "assets/models/props")));
    CHECK(get("mealkit.project").find("packInclude models/things models/tree.glb\nwebChunks models/things/* sounds\n") != std::string::npos);
    CHECK(get("assets/scenes/a.scene").find("field model models/things/crate.glb\r\n") != std::string::npos && get("view/Hud.cpp").find("load(\"models/props/\"") != std::string::npos);
    CHECK(undo().empty() && get("assets/scenes/a.scene") == scene && get("assets/models/props/old/barrel.glb") == "x");

    // A screen takes its files in art/ui along, not those of a screen with a longer name
    CHECK(rename("ui/shop/item.ui", "ui/goods.ui").empty() && get("art/ui/samples/goods.values") == "a = 1\n" && get("art/ui/samples/goods.ShopVm@ko.values") == "a = 1\n");
    CHECK(get("art/ui/samples/shop_item.big.values") == "a = 1\n" && get("view/Hud.cpp").find("#include \"ui/shop/item.ui.h\"\n// ui/goods.ui: the shop\nopen(\"ui/goods.ui\");") == 0);
    CHECK(undo().empty() && get("art/ui/samples/shop_item.values") == "a = 1\n");

    // A voice in every language, by either name
    put("assets/voices/en/guard/hurt.wav", "e");
    put("assets/voices/ko/guard/hurt.wav", "k");
    put("assets/voices/placeholders.txt", "# list\n0123456789abcdef ko/guard/hurt.wav\n");
    for (const bool named : {true, false}) {
        CHECK(rename(named ? "voices/guard/hurt.wav" : "voices/ko/guard/hurt.wav", named ? "voices/guard/ow.wav" : "voices/ko/guard/ow.wav").empty());
        CHECK(get("assets/voices/en/guard/ow.wav") == "e" && get("assets/voices/ko/guard/ow.wav") == "k" && get("assets/voices/placeholders.txt") == "# list\n0123456789abcdef ko/guard/ow.wav\n");
        CHECK(startsWithText(get("assets/sounds.events"), "event spark\nclips sounds/a.wav voices/guard/ow.wav\n") && undo().empty());
    }
    CHECK(count("voices/en/guard/hurt.wav", Kind::Path) == 1);
    CHECK(!planRename(folder, "voices/en/guard/hurt.wav", "voices/ko/guard/ow.wav").error.empty());
    CHECK(rename("voices/en", "voices/en-US").empty() && get("assets/voices/en-US/guard/hurt.wav") == "e" && get("assets/sounds.events").find("voices/guard/hurt.wav") != std::string::npos && undo().empty());

    // Names relative to their file, and a shader named by models
    put("assets/models/hut.gltf", "{\"images\":[{\"uri\":\"wood%20dark.png\"},{\"uri\":\"data:image/png;base64,xx\"}],\"buffers\":[{\"uri\" : \"hut.bin\"}],\"m\":{\"mealkit_surface\":\"lava\"}}");
    put("assets/models/hut.bin", "x");
    put("assets/models/wood dark.png", "x");
    put("assets/shaders/lava.surface.hlsl", "// Generated by MkRender from lava.matgraph: edit the graph, not this file\n");
    put("assets/shaders/lava.matgraph", "@format matgraph 1\n");
    CHECK((assetsNamedBy(folder, "models/hut.gltf") == std::vector<std::string>{"models/hut.bin", "models/wood dark.png", "shaders/lava.surface.hlsl"}));
    CHECK(rename("models/hut.gltf", "models/houses/hut.gltf").empty() && get("assets/models/houses/hut.gltf").find("\"../wood%20dark.png\"") != std::string::npos &&
          get("assets/models/houses/hut.gltf").find("\"uri\" : \"../hut.bin\"") != std::string::npos && undo().empty());
    CHECK(rename("models/hut.bin", "models/data/hut.bin").empty() && get("assets/models/hut.gltf").find("\"data/hut.bin\"") != std::string::npos && undo().empty());
    CHECK(rename("shaders/lava.matgraph", "shaders/magma.matgraph").empty() && get("assets/models/hut.gltf").find("\"mealkit_surface\":\"magma\"") != std::string::npos);
    CHECK(startsWithText(get("assets/shaders/magma.surface.hlsl"), "// Generated by MkRender from magma.matgraph:") && undo().empty() && get("assets/shaders/lava.matgraph") != "(none)");

    // What can't be changed here stops the rename: exported models, installed modules
    const std::string json = "{\"extras\":{\"mealkit_surface\":\"lava\"}}";
    put("assets/models/pool.glb", std::string("glTF\2\0\0\0\0\0\0\0", 12) + static_cast<char>(json.size()) + std::string("\0\0\0JSON", 7) + json);
    plan = planRename(folder, "shaders/lava.surface.hlsl", "shaders/magma.surface.hlsl");
    CHECK(plan.error.empty() && plan.left().size() == 1 && plan.left()[0].file == "assets/models/pool.glb" && plan.left()[0].line == 0);
    CHECK(!applyRename(plan).empty() && get("assets/shaders/lava.matgraph") != "(none)" && applyRename(plan, true).empty() && undo().empty());
    put("modules/health/assets/ui/bar.ui", "image ui/shop/item.ui\nuse x modules/health/ui/part.ui\n");
    put("modules/health/assets/ui/part.ui", "x\n");
    CHECK(count("modules/health/ui/part.ui", Kind::Path) == 1 && planRename(folder, "ui/shop/item.ui", "ui/shop/thing.ui").left().size() == 1);
    CHECK(!planRename(folder, "modules/health/ui/part.ui", "modules/health/ui/piece.ui").error.empty());
    // The same word in the code of a module that module.ps1 copied in isn't listed; in the project's own module it is
    put("modules/health/tests/T.cpp", "load(\"spark\");\n");
    const int maybes = count("effects/spark.fx", Kind::Maybe);
    put("modules/health/module.files", "source engine health 1.0.0\n");
    CHECK(count("effects/spark.fx", Kind::Maybe) == maybes - 1);

    // Names that can't be
    for (const auto& [from, to] : std::vector<std::pair<std::string, std::string>>{
             {"models/gone.glb", "models/x.glb"}, {"models/tree.glb", "models/tree.glb"}, {"models/tree.glb", "models/props/crate.glb"}, {"models/tree.glb", "models/tree.png"},
             {"models/tree.glb", "../tree.glb"}, {"models/tree.glb", "models//tree.glb"}, {"models/tree.glb", "tree.glb"}, {"models/tree.glb", "models/a tree.glb"}, {"models/tree.glb", "models/a:b.glb"},
             {"models/tree.glb", ""}, {"effects/spark.fx", "models/spark.fx"}, {"ui/theme.ui", "ui/look.ui"}, {"sounds.events", "sounds/all.events"}, {"models", "things"}, {"models/props", "models/props/more"}})
        CHECK(!planRename(folder, from, to).error.empty());
    CHECK(!planRename(str(root / "references"), "models/tree.glb", "models/oak.glb").error.empty()); // no project

    // The command lines
    const auto command = [&](std::vector<std::string> args) {
        args.insert(args.begin(), "tool");
        std::vector<char*> argv;
        for (std::string& a : args) argv.push_back(a.data());
        return runReferences(static_cast<int>(argv.size()), argv.data());
    };
    CHECK(command({"--project", folder, "--dry-run"}) == -1);
    CHECK(command({"--uses", "models/tree.glb", "--project", folder}) == 0 && command({"--uses", "models/tree.glb"}) == 1);
    CHECK(command({"--rename-asset", "models/tree.glb", "--to", "models/oak.glb", "--project", folder, "--dry-run"}) == 0 && get("assets/models/tree.glb") == "x");
    CHECK(command({"--rename-asset", "models/tree.glb", "--project", folder}) == 1);
    CHECK(command({"--rename-asset", "models/tree.glb", "--to", "models/oak.glb", "--project", folder}) == 0 && get("assets/models/oak.glb") == "x");
    CHECK(command({"--undo-rename", "--project", folder, "--dry-run"}) == 0 && get("assets/models/oak.glb") == "x" && command({"--undo-rename", "--project", folder}) == 0);
    CHECK(command({"--undo-rename", "--project", folder}) == 1);

    // The last 20 are kept
    for (int i = 0; i < 25; ++i) CHECK(rename(i % 2 ? "models/oak.glb" : "models/tree.glb", i % 2 ? "models/tree.glb" : "models/oak.glb").empty());
    int kept = 0;
    while (undo().empty()) ++kept;
    CHECK(kept == 20);
}

} // namespace

// Project files, the known projects of the user folder and the engine a project opens with
void testProjects(const fs::path& root) {
    setUserDirectory(root / "project_user");
    const fs::path engine = root / "engine", game = root / "games" / "One", sample = engine / "samples" / "arena", noName = root / "games" / "NoName";
    CHECK(writeFile(str(engine / "VERSION"), "0.9.1\n") && writeFile(str(engine / "tools" / "new_project.ps1"), "\n"));
    CHECK(writeFile(str(game / "mealkit.project"), "# note\n@format project 1\nname One\nengine ../../engine\nengineVersion 0.9.1\ncreated 2026-12-22\n"));
    CHECK(writeFile(str(sample / "mealkit.project"), "@format project 1\nname arena\nicon art\\\\logo.png\n"));
    CHECK(writeFile(str(noName / "mealkit.project"), "@format project 1\n"));

    ProjectInfo p;
    CHECK(readProject(str(game), p) && p.valid && p.name == "One" && p.engineVersion == "0.9.1" && p.created == "2026-12-22");
    CHECK(sameDirectory(p.engine, str(engine))); // from the project folder, not the working folder
    CHECK(sameDirectory(projectEngine(p), str(engine)));
    CHECK(projectIconFile(p).empty());
    CHECK(writeFile(str(game / "icon.png"), "png") && !projectIconFile(p).empty());
    CHECK(projectModified(p.directory) > 0 && projectModified(str(root / "nowhere")) == 0);

    CHECK(readProject(str(sample), p) && p.engine.empty() && sameDirectory(projectEngine(p), str(engine)));
    CHECK(projectIconFile(p).empty());
    CHECK(writeFile(str(sample / "art" / "logo.png"), "png") && !projectIconFile(p).empty());
    CHECK(!readProject(str(noName), p) && !p.valid && !p.directory.empty());
    CHECK(!readProject(str(root / "nowhere"), p));
    p.engine = str(root / "nowhere");
    CHECK(projectEngine(p).empty());

    CHECK(engineEditor(str(engine)).empty() && engineEditor("").empty());
#if defined(_WIN32)
    const std::string exe = ".exe";
#else
    const std::string exe;
#endif
    const fs::path bin = engine / "build" / "Editor" / "bin";
    CHECK(writeFile(str(bin / ("MkEditor" + exe)), "x") && engineEditor(str(engine)) == str(bin / ("MkEditor" + exe)));
    CHECK(installedManager().empty());
    const std::string manager = userPath("manager");
    CHECK(writeFile(joinPath(manager, "MkManager" + exe), "x") && installedManager() == joinPath(manager, "MkManager" + exe));

    addRecentProject(str(noName));
    addRecentProject(str(sample));
    addRecentProject(str(game));
    setFavoriteProject(str(sample), true);
    const std::vector<ProjectInfo> known = knownProjects(8);
    CHECK(known.size() == 2 && known[0].name == "arena" && known[1].name == "One"); // favorite first, each once, unreadable left out
    CHECK(knownProjects(1).size() == 1);
}

void testLineDiff() {
    CHECK(lineDiff("a\nb\n", "a\nb\n").empty());
    CHECK(lineDiff("a\nb\nc\nd\ne\nf\n", "a\nb\nc\nX\ne\nf\n", 1) == "@@ -3,3 +3,3 @@\n c\n-d\n+X\n e\n");
    CHECK(lineDiff("", "a\nb\n") == "@@ -0,0 +1,2 @@\n+a\n+b\n");
    CHECK(lineDiff("a\nb\n", "") == "@@ -1,2 +0,0 @@\n-a\n-b\n");
    CHECK(lineDiff("1\n2\n3\n4\n5\n6\n7\n", "0\n1\n2\n3\n4\n5\n6\n", 1) == "@@ -1,1 +1,2 @@\n+0\n 1\n@@ -6,2 +7,1 @@\n 6\n-7\n");
    CHECK(lineDiff("a", "a\n")[0] == '\\');
    // Applied to the old lines, a difference of everything gives the new ones
    std::mt19937 random(7);
    for (int round = 0; round < 300; ++round) {
        const auto text = [&] {
            std::string out;
            for (unsigned n = random() % 14; n > 0; --n) (out += static_cast<char>('a' + random() % 4)) += '\n';
            return out;
        };
        const std::string a = text(), b = text();
        std::string wasA, wasB;
        const std::string diff = lineDiff(a, b, 100);
        for (size_t at = 0; at < diff.size(); at = diff.find('\n', at) + 1) {
            const std::string line = diff.substr(at, diff.find('\n', at) + 1 - at);
            if (line[0] == '@') continue;
            if (line[0] != '+') wasA += line.substr(1);
            if (line[0] != '-') wasB += line.substr(1);
        }
        CHECK(a == b ? diff.empty() : wasA == a && wasB == b);
    }
}

void testWrite(const fs::path& root) {
    const fs::path project = root / "write" / "game";
    const std::string file = str(project / "assets" / "things" / "one.thing"), from = str(root / "write" / "new.txt"), base = str(root / "write" / "base.txt");
    CHECK(writeFile(str(project / "mealkit.project"), "name One\n") && writeFile(file, "\xEF\xBB\xBF" "a\r\nbad old\r\n"));
    int checked = 0;
    const WriteRules rules{{".thing"}, [&](const std::string& text) {
        ++checked;
        CHECK(text.find('\r') == std::string::npos && text[0] != '\xEF');
        std::vector<Finding> out;
        int line = 0;
        for (const std::string& l : splitLines(text)) {
            ++line;
            if (l.rfind("bad", 0) == 0 || l == "hm") out.push_back({l != "hm", line, l});
        }
        return out;
    }};
    const auto now = [&] {
        std::string text;
        return readFile(file, text) ? text : std::string("(none)");
    };
    WriteJob job;
    std::vector<std::string> args = {"tool", "--write", "things/one.thing", "--from", from, "--dry-run"};
    std::vector<char*> argv;
    for (std::string& a : args) argv.push_back(a.data());
    for (int i = 1; i < static_cast<int>(argv.size()); ++i) CHECK(job.take(i, static_cast<int>(argv.size()), argv.data()));
    CHECK(job.asked() && !job.undo && job.dryRun && job.from == from && job.file == "things/one.thing");
    CHECK(runWrite(job, rules) == 1); // no project
    job.project = str(project);
    const std::string first = now();

    CHECK(writeFile(from, "a\nhm\nbad old\n") && runWrite(job, rules) == 0 && now() == first && !pathExists(str(project / "build"))); // a preview writes nothing
    job.dryRun = false;
    CHECK(writeFile(from, "a\nbad old\nbad new\n") && runWrite(job, rules) == 1 && now() == first);
    CHECK(writeFile(from, "bad old\nbad old\n") && runWrite(job, rules) == 1 && now() == first); // a second one of the same
    CHECK(writeFile(from, std::string("a\0b\n", 4)) && runWrite(job, rules) == 1);
    CHECK(writeFile(from, "a \xC3\n") && runWrite(job, rules) == 1 && writeFile(from, "a \xE2\x82") && runWrite(job, rules) == 1);

    CHECK(writeFile(from, "a\nhm \xED\x95\x9C\nbad old\n") && writeFile(base, "a\nother\n"));
    job.base = base;
    CHECK(runWrite(job, rules) == 1 && now() == first); // made from another text
    CHECK(writeFile(base, "a\nbad old\n") && runWrite(job, rules) == 0);
    const std::string second = "a\r\nhm \xED\x95\x9C\r\nbad old\r\n"; // the file keeps its line ends
    CHECK(now() == second);
    job.base.clear();
    checked = 0;
    CHECK(runWrite(job, rules) == 0 && checked == 0 && now() == second); // the same again
    CHECK(writeFile(from, "b\n") && runWrite(job, rules) == 0 && now() == "b\r\n");

    WriteJob undo;
    undo.project = job.project, undo.file = job.file, undo.undo = undo.dryRun = true;
    CHECK(runWrite(undo, rules) == 0 && now() == "b\r\n");
    undo.dryRun = false;
    CHECK(runWrite(undo, rules) == 0 && now() == second);
    CHECK(writeFile(file, "mine\n") && runWrite(undo, rules) == 1 && now() == "mine\n"); // edited since
    CHECK(writeFile(file, second) && runWrite(undo, rules) == 0 && now() == first);
    CHECK(runWrite(undo, rules) == 1);

    job.file = undo.file = "things/new/two.thing";
    const std::string made = str(project / "assets" / "things" / "new" / "two.thing");
    CHECK(runWrite(job, rules) == 0 && pathExists(made) && runWrite(undo, rules) == 0 && !pathExists(made)); // undo of a new file
    for (int i = 0; i < 25; ++i) CHECK(writeFile(from, std::to_string(i) + "\n") && runWrite(job, rules) == 0);
    int undone = 0;
    while (undone < 30 && runWrite(undo, rules) == 0) ++undone;
    CHECK(undone == 20 && pathExists(made));

    WriteRules tests = rules; // a tool whose files are in another folder of the project
    tests.folder = "tests";
    job.file = undo.file = "two.thing";
    CHECK(writeFile(from, "a\n") && runWrite(job, tests) == 0 && pathExists(str(project / "tests" / "two.thing")) && !pathExists(str(project / "assets" / "two.thing")));
    CHECK(runWrite(undo, tests) == 0 && !pathExists(str(project / "tests" / "two.thing")));

    for (const char* bad : {"../one.thing", "things/../../one.thing", "/one.thing", "C:/one.thing", "things\\one.thing", "things//one.thing", "things/one.txt", ".thing", "things/"}) {
        job.file = bad;
        CHECK(runWrite(job, rules) == 1);
    }
#if !defined(_WIN32)
    fs::create_directory_symlink(root, project / "assets" / "out");
    job.file = "out/one.thing";
    CHECK(runWrite(job, rules) == 1 && !pathExists(str(root / "one.thing")));
#endif
}

// --check-files, --check-file, and reading what they print
void testChecks(const fs::path& root) {
    const fs::path project = root / "checks" / "game";
    CHECK(writeFile(str(project / "mealkit.project"), "@format project 1\nname One\n") && writeFile(str(project / "assets" / "b" / "one.thing"), "ok\r\nbad here\r\nhm\r\n") &&
          writeFile(str(project / "assets" / "a.thing"), "ok\n") && writeFile(str(project / "assets" / "a.other"), "bad\n") && writeFile(str(project / "assets" / ".git" / "x.thing"), "bad\n") &&
          writeFile(str(project / "modules" / "quest" / "assets" / "q.thing"), "bad\xFF\n"));
    std::vector<std::string> seen;
    WriteJob job;
    const WriteRules rules{{".thing"}, [&](const std::string& text) {
        seen.push_back(job.file);
        std::vector<Finding> out;
        int line = 0;
        for (const std::string& l : splitLines(text)) {
            ++line;
            if (l == "hm" || l.rfind("bad", 0) == 0) out.push_back({l != "hm", line, l});
        }
        return out;
    }};
    const auto take = [&](std::vector<std::string> args) {
        std::vector<char*> argv;
        for (std::string& a : args) argv.push_back(a.data());
        job = {};
        job.project = str(project);
        for (int i = 0; i < static_cast<int>(argv.size()); ++i) CHECK(job.take(i, static_cast<int>(argv.size()), argv.data()));
        CHECK(job.asked());
    };
    take({"--check-files"});
    CHECK(runWrite(job, rules) == 1 && seen == (std::vector<std::string>{"a.thing", "b/one.thing"})); // the module's isn't text, so nobody reads it
    seen.clear();
    take({"--check-file", "a.thing", "--check-file", "a.thing"});
    CHECK(runWrite(job, rules) == 0 && seen.size() == 2);
    take({"--check-file", "../a.thing"});
    CHECK(runWrite(job, rules) == 1);
    take({"--check-file", "none.thing"});
    CHECK(runWrite(job, rules) == 1);
    job.project = str(root / "nothing");
    CHECK(runWrite(job, rules) == 1);

    const CheckedFile bad{"assets/b c.thing", {{true, 12, "two\nlines: x"}, {false, 0, "line 3 is odd"}}}, good{"assets/a.thing", {}};
    const std::string printed = "Game One\n" + checkedText(bad) + checkedText(good) + "CHECKED 2 file(s), 1 error(s), 1 warning(s)\r\n";
    bool done = false;
    const std::vector<CheckedFile> read = parseChecked(printed, &done);
    CHECK(done && read.size() == 2 && read[0].file == bad.file && read[0].failed() && read[0].findings.size() == 2 && !read[1].failed());
    CHECK(read.size() == 2 && read[0].findings[0].line == 12 && read[0].findings[0].text == "two lines: x" && !read[0].findings[1].error && read[0].findings[1].text == "line 3 is odd");
    CHECK(parseChecked("CHECK ok a\n", &done).size() == 1 && !done);
}

void testFormats(const fs::path& root) {
    const auto kindOf = [](const char* path) { const Format* f = formatOf(path); return std::string(f ? f->files : "(none)"); };
    CHECK(kindOf("assets/ui/menu.ui") == "*.ui" && kindOf("modules/quest/assets/ui/q.ui") == "*.ui" && kindOf("modules/quest/src/q.ui") == "(none)");
    CHECK(kindOf("mealkit.project") == "mealkit.project" && kindOf("tests/a/b.scenario") == "*.scenario" && kindOf("assets/strings/ko.txt") == "*.txt" && kindOf("assets/readme.txt") == "(none)");
    CHECK(kindOf("assets/effects/.fx") == "(none)" && kindOf("assetsx/ui/a.ui") == "(none)");

    const Format& ui = *formatOf("assets/ui/a.ui");
    const auto errors = [](const Format& f, std::string_view text) {
        std::string out;
        for (const Finding& x : checkFormat(f, text)) out += (x.error ? "E" : "W") + std::to_string(x.line) + " ";
        return out;
    };
    CHECK(errors(ui, "# x\n@format ui 1\nboard a 1 1\nend\n").empty() && errors(ui, "board a 1 1\n").empty() && errors(ui, "").empty() && errors(ui, "\xEF\xBB\xBF@format ui 1\r\n").empty());
    CHECK(errors(ui, "@format ui 9\n") == "W1 " && errors(ui, "@format effect 1\n") == "E1 " && errors(ui, "@format ui x\n") == "E1 ");
    CHECK(errors(ui, "@format ui 1\n@format ui 1\n") == "E2 " && errors(ui, "board\n@format ui 1\n") == "E2 " && errors(ui, "a\xFF") == "E0 ");
    CHECK(errors(ui, "a\n<<<<<<< ours\nb\n=======\nc\n>>>>>>> theirs\n") == "E2 E6 ");
    const Format& rec = *formatOf("tests/a.rec");
    CHECK(rec.binary() && errors(rec, std::string("MKINPUT1\3\0\0\0", 12)).empty() && errors(rec, std::string("MKINPUT1\4\0\0\0", 12)) == "W0 " && errors(rec, "MKINPUT1\3") == "E0 " && errors(rec, "x") == "E0 ");
    CHECK(errors(*formatOf("tests/a.scenario"), "seed 1\ntick 1 a == 2\n").empty());

    const fs::path project = root / "formats";
    CHECK(writeFile(str(project / "mealkit.project"), "@format project 1\nname x\n") && writeFile(str(project / "assets" / "ui" / "a.ui"), "@format fx 1\n") &&
          writeFile(str(project / "build" / "a.scenario"), "\xFF") && writeFile(str(project / "modules" / "m" / "assets" / "ui" / "b.ui"), "@format ui 1\n") && writeFile(str(project / "assets" / "a.png"), "\xFF"));
    const std::vector<CheckedFile> all = checkFormats(str(project));
    CHECK(all.size() == 3 && all[0].file == "assets/ui/a.ui" && all[0].failed() && all[1].file == "mealkit.project" && !all[1].failed() && all[2].file == "modules/m/assets/ui/b.ui");
}

// What the fuzzer found: an op must not make a document that reads back as another one
void testCoeditOddValues() {
    using namespace coedit;
    Doc doc, again;
    std::string error, why;
    CHECK(doc.parse("@format scene 6\nentity\nid 1\nname a\nfield p 1;2\nend\n", error));
    CHECK(doc.apply({.type = OpType::Set, .id = 1, .key = "name", .value = "b \r "}) && doc.value(1, "name") == "b");
    CHECK(!doc.apply({.type = OpType::Set, .id = 1, .key = "name", .value = "b\nend"}, &why) && !why.empty());
    CHECK(!doc.apply({.type = OpType::Set, .id = 1, .key = "field x\ny", .value = "1"}) && !doc.apply({.type = OpType::Elem, .id = 1, .key = "field p", .value = "1\nend", .how = "s;"}));
    CHECK(again.parse(doc.text(), error) && doc.difference(again).empty());
    TableDoc table, read;
    CHECK(table.parse("@format table 1\n lost\nx\r \nrow a\nx 1\r\nx 2\n", error) && table.value("", "x").empty() && !table.hasLine("", "") && table.value("a", "x") == "2");
    for (const char* path : {"row", "#x", "@x"}) CHECK(!table.apply({.type = OpType::Table, .key = "t", .value = tableParts({"a", path, "1"}), .how = "s"}));
    CHECK(table.apply({.type = OpType::Table, .key = "t", .value = tableParts({"b", "", "x 1\r\ny 2\r"}), .how = "i"}) && table.value("b", "y") == "2");
    CHECK(read.parse(table.text(), error) && read.text() == table.text());
    live::Instance info;
    CHECK(!live::parseInfo("{\"port\":1e300,\"token\":\"x\"}", info) && !live::parseInfo("{\"port\":-5,\"token\":\"x\"}", info));
    CHECK(live::parseInfo("{\"port\":80,\"pid\":-1,\"protocol\":1e99,\"token\":\"x\"}", info) && info.port == 80 && info.pid == 0 && info.protocol == 0);
}

int main() {
    const fs::path root = fs::current_path() / "contract_test_files";
    std::error_code ec;
    fs::remove_all(root, ec);
    fs::create_directories(root);

    testText();
    testFiles(root);
    testUser(root);
    testTools(root);
    testProjects(root);
    testJson();
    testLive(root);
    testPreview(root);
    testEvents(root);
    testModules();
    testCoedit();
    testCoeditSession();
    testCoeditElems();
    testCoeditAssets();
    testCoeditPaint();
    testSessionFiles(root);
    testCoeditTables();
    testCoeditResume();
    testCoeditNet();
    testCoeditNetBothWays();
    testCoeditHost();
    testLineDiff();
    testWrite(root);
    testChecks(root);
    testFormats(root);
    testCoeditOddValues();
    testReferences(root);

    fs::remove_all(root, ec);
    std::printf(g_failures ? "FAILED (%d)\n" : "PASS\n", g_failures);
    return g_failures ? 1 : 0;
}
