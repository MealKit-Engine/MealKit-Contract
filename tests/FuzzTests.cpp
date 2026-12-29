// Broken input for everything in mkcontract that reads text or bytes from somewhere else (mkcontract/Fuzz.h has the options).
// Beside not crashing, what was read must come out the same after it was written and read again.
#include "mkcontract/Fuzz.h"

#include "mkcontract/CoeditPaint.h"
#include "mkcontract/CoeditSession.h"
#include "mkcontract/Events.h"
#include "mkcontract/Formats.h"
#include "mkcontract/Json.h"
#include "mkcontract/Live.h"
#include "mkcontract/Modules.h"
#include "mkcontract/Text.h"
#include "mkcontract/Write.h"

#include <cstdlib>

using namespace mkcontract;
using namespace mkcontract::coedit;

namespace {

void must(bool ok, const char* what) {
    if (ok) return;
    std::fprintf(stderr, "wrong: %s\n", what);
    std::abort(); // Fuzz.h keeps the input
}
#define MUST(cond) must(cond, #cond)

const char* const kScene = "# MealKit scene\n@format scene 6\n\nsun 0.3 0.8 0.2\nsunColor #FFF4E0\nsky #88AACC\ngroundColor #445566\nfog 0 0\nhdri sky.hdr\nhdriIntensity 1\nhdriRotation 0\n"
                           "post exposure 1.2\n\nentity\nid 1\nname floor\nkind box\nposition 0 0 0\nrotation 0 0 0 1\nscale 10 1 10\ncolor #FFFFFF\nflags 1\nfield size.x 3\nend\n\n"
                           "entity\nid 2\nname hero\nkind spawn_point\nparent 1\nlayer people\nprefab 2 1 prefabs/hero.prefab\noverride position\nposition 0 1 0\nrotation 0 0 0 1\nscale 1 1 1\n"
                           "model hero.glb\ncolor #FFFFFF\nflags 0\nfield path 0 0 0;1 0 0\nend\n";
const char* const kOps = "set\t1\tposition\t1 2 3\nset\tenv\tfog\t1 2\nunset\t2\tlayer\ncreate\t9\t0\tentity\\nid 9\\nname x\\nkind box\\nposition 0 0 0\\nrotation 0 0 0 1\\nscale 1 1 1\\ncolor #FFFFFF\\nflags 0\\nend\n"
                         "delete\t2\nmove\t2\t1\nelem\t2\tfield path\ts;\t1\t5 5 5\nasset\tt/h.png\th\t4 0 0 2 1 00010002\nasset\tt/s.scatter\ta\t1 2 3 0 1;4 5 6 0 1\n"
                         "asset\tt/s.scatter\te\t1 2 3\nasset\tt/s.scatter\tr\t0 1 2 3 0 1\nasset\tt/s.scatter\tx\t0 1\nasset\tt/s.scatter\tt\t1\ntable\ttables/a.table\to\trow a\\nx 1\\n\n"
                         "table\ttables/a.table\ts\ta\\tx\\t2\ntable\ttables/a.table\ti\tb\\t\\tx 3\ntable\ttables/a.table\tm\tb\\ta\ntable\ttables/a.table\td\tb\n";
const char* const kTable = "# Weapons\n@format table 1\n\nspeed 3\n\nrow sword\ndamage 5\nname Sword\n\nrow bow\ndamage 3\n";

std::string text(std::string_view s) { return std::string(s); }

void readScene(std::string_view in) {
    Doc doc, again;
    std::string error;
    if (!doc.parse(in, error)) return;
    MUST(again.parse(doc.text(), error));
    MUST(again.text() == doc.text());
    if (doc.difference(doc).empty()) MUST(doc.difference(again).empty()); // a file with an id or a field twice differs from itself: lines are found by name
    for (const uint32_t id : doc.ids()) (void)doc.entityText(id), (void)doc.nextId(id);
}

void readOps(std::string_view in) {
    std::vector<Op> ops, again;
    std::string error;
    const bool ok = parseOps(in, ops, error);
    if (ok) MUST(parseOps(opsText(ops), again, error) && again == ops);
    Doc doc;
    MUST(doc.parse(kScene, error));
    PaintedFiles painted;
    TableDoc table;
    MUST(table.parse(kTable, error));
    for (const Op& op : ops) {
        if (op.type == OpType::Asset) painted.add(op);
        else if (op.type == OpType::Table) table.apply(op);
        else doc.apply(op);
    }
    (void)painted.snapshot();
    Doc saved;
    MUST(saved.parse(doc.text(), error) && saved.text() == doc.text()); // no op may make a scene that reads as another one
    TableDoc savedTable;
    MUST(savedTable.parse(table.text(), error) && savedTable.text() == table.text());
}

void readTable(std::string_view in) {
    TableDoc doc, again;
    std::string error;
    if (!doc.parse(in, error)) return;
    MUST(again.parse(doc.text(), error) && again.text() == doc.text());
}

// What two editors send, one line each: "1<line>" and "2<line>"
void serve(std::string_view in) {
    Server server(kScene, "hash");
    MUST(server.valid());
    size_t lines = 0;
    while (!in.empty() && ++lines < 200) {
        const size_t end = in.find('\n');
        const std::string_view line = in.substr(0, end);
        in.remove_prefix(end == std::string_view::npos ? in.size() : end + 1);
        if (line.empty()) continue;
        for (const Server::Out& o : server.receive(line[0] == '2' ? 2 : 1, line.substr(1))) {
            ServerEvent event;
            std::string error;
            MUST(o.line.find('\n') == std::string::npos);
            MUST(parseServerLine(o.line, event, error)); // what the server says can be read
        }
    }
    server.disconnect(1);
}

std::string session() {
    std::string out = "1" + helloLine("hash", "one", {}, "a") + "\n2" + helloLine("hash", "two", {}, "b") + "\n1" + pingLine() + "\n1" + presenceLine("1 2") + "\n2" + idsLine() + "\n";
    std::vector<Op> ops;
    std::string error;
    parseOps(kOps, ops, error);
    for (size_t i = 0; i < ops.size(); ++i) out += (i % 2 ? "2" : "1") + opLine(static_cast<uint32_t>(i / 2 + 1), ops[i]) + "\n";
    return out + "1" + byeLine() + "\n1" + helloLine("hash", "one", {}, "a", 3) + "\n";
}

std::string served() { // what a server answers
    Server server(kScene, "hash");
    std::string out;
    std::string in = session();
    for (size_t at = 0; at < in.size();) {
        const size_t end = in.find('\n', at);
        for (const Server::Out& o : server.receive(in[at] == '2' ? 2 : 1, std::string_view(in).substr(at + 1, end - at - 1))) out += o.line + "\n";
        at = end + 1;
    }
    return out;
}

void readServer(std::string_view in) {
    while (!in.empty()) {
        const size_t end = in.find('\n');
        ServerEvent event;
        std::string error;
        parseServerLine(in.substr(0, end), event, error);
        in.remove_prefix(end == std::string_view::npos ? in.size() : end + 1);
    }
}

std::string jsonText(const Json& j) {
    switch (j.type) {
    case Json::Type::Null: return "null";
    case Json::Type::Bool: return j.boolean ? "true" : "false";
    case Json::Type::Number: {
        char out[40];
        std::snprintf(out, sizeof(out), "%.17g", j.number);
        return out;
    }
    case Json::Type::String: return jsonString(j.string);
    case Json::Type::Array: {
        std::string out = "[";
        for (size_t i = 0; i < j.array.size(); ++i) out += (i ? "," : "") + jsonText(j.array[i]);
        return out + "]";
    }
    case Json::Type::Object: break;
    }
    std::string out = "{";
    for (const auto& [key, value] : j.object) out += (out.size() > 1 ? "," : "") + jsonString(key) + ":" + jsonText(value);
    return out + "}";
}

void readJson(std::string_view in) {
    Json j, again;
    if (Json::parse(in, j)) MUST(Json::parse(jsonText(j), again) && jsonText(again) == jsonText(j));
    live::Instance info;
    if (live::parseInfo(in, info)) {
        live::Instance same;
        MUST(live::parseInfo(live::infoJson(info), same) && same.port == info.port && same.token == info.token && same.pid == info.pid);
    }
}

void readLines(std::string_view in) {
    for (const std::string& line : splitLines(in)) {
        FormatLine f;
        if (parseFormatLine(line, f) == FormatParse::Ok) MUST(!f.kind.empty() && f.version > 0);
        std::string key, value;
        splitKeyValue(line, key, value);
        splitWords(line);
    }
    parseModuleList(text(in));
    for (const Format& f : formats()) checkFormat(f, in);
    formatOf(in);
    // What was checked reads back as it was
    std::vector<CheckedFile> files = parseChecked(in), again;
    std::string printed;
    for (const CheckedFile& f : files) printed += checkedText(f);
    again = parseChecked(printed);
    MUST(again.size() == files.size());
    for (size_t i = 0; i < files.size(); ++i) MUST(again[i].file == files[i].file && again[i].findings.size() == files[i].findings.size());
}

void readScatter(std::string_view in) {
    std::vector<ScatterItem> items, again;
    if (!readScatterFile(in, items)) return;
    MUST(readScatterFile(scatterFileText(items), again) && again.size() == items.size());
}

void readEvents(std::string_view in) {
    live::EventReader whole, pieces;
    std::vector<live::Event> a, b;
    whole.feed(in, a);
    for (size_t at = 0; at < in.size(); at += 3) pieces.feed(in.substr(at, 3), b);
    MUST(a.size() == b.size());
    for (size_t i = 0; i < a.size(); ++i) MUST(a[i].topic == b[i].topic && a[i].data == b[i].data);
}

void diff(std::string_view in) { // the first half against the second
    const size_t half = in.size() / 2;
    MUST(lineDiff(in.substr(0, half), in.substr(half)).empty() == (in.substr(0, half) == in.substr(half)));
}

} // namespace

std::vector<fuzz::Target> fuzz::targets() {
    const std::string json = R"({"protocol":1,"kind":"game","pid":12,"port":27220,"token":"ab","project":"A \"b\" \u00e9\ud83d\ude00","engine":"0.9.1","url":"http://127.0.0.1/","list":[1,-2.5e3,true,null,{}]})";
    const std::string lines = "# comment\n@format project 1\nname My Game\nengine = ../x\nCHECK FAIL assets/a.ui\n  error line 3: bad\n  warning: odd\nCHECKED 1 file(s), 1 error(s), 1 warning(s)\n";
    const std::string modules = "installed\tquest\t0.1.0\t1\t2\turl\tsource\tQuests\tsummary\ttags\nregistry\tquest\t-\turl\ta\tb\tc\td\te\tf\n";
    return {{"scene", readScene, {kScene}},
            {"ops", readOps, {kOps}},
            {"table", readTable, {kTable}},
            {"session", serve, {session()}},
            {"answers", readServer, {served()}},
            {"json", readJson, {json, "[[[[]]]]", "\"x\""}},
            {"lines", readLines, {lines, modules, std::string("MKINPUT1\x03\0\0\0\x01\0\0\0", 16)}},
            {"scatter", readScatter, {"@format scatter 1\ni 1.000 2.000 3.000 0.500 1.000\ni 0.000 0.000 -3.000 0.000 2.000\n"}},
            {"events", readEvents, {": hi\n\nevent: a\ndata: 1\ndata: 2\r\n\r\ndata:x\n\n"}},
            {"diff", diff, {"a\nb\nc\nd\na\nx\nc\nd\n"}}};
}

MKCONTRACT_FUZZ_MAIN
