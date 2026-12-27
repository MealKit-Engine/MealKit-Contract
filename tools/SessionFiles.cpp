#include "SessionFiles.h"

#include "mkcontract/Files.h"

#include <climits>
#include <cstdlib>
#include <cstring>

#if defined(__clang__) || defined(__GNUC__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-function"
#pragma GCC diagnostic ignored "-Wmissing-field-initializers"
#elif defined(_MSC_VER)
#pragma warning(push, 0)
#pragma warning(disable : 4505 4996)
#endif
#define STB_IMAGE_IMPLEMENTATION
#define STB_IMAGE_STATIC
#define STBI_ONLY_PNG
#define STBI_NO_STDIO
#include "../third_party/stb/stb_image.h"
#define STB_IMAGE_WRITE_IMPLEMENTATION
#define STB_IMAGE_WRITE_STATIC
#define STBI_WRITE_NO_STDIO
#include "../third_party/stb/stb_image_write.h"
#if defined(__clang__) || defined(__GNUC__)
#pragma GCC diagnostic pop
#elif defined(_MSC_VER)
#pragma warning(pop)
#endif

namespace mkcontract::coedit {
namespace {

bool endsWith(const std::string& s, const char* end) {
    const size_t n = std::strlen(end);
    return s.size() >= n && s.compare(s.size() - n, n, end) == 0;
}

void bigEndian(std::string& out, uint32_t v) {
    for (int shift = 24; shift >= 0; shift -= 8) out += static_cast<char>((v >> shift) & 255u);
}

void chunk(std::string& out, const char* type, const std::string& data) {
    bigEndian(out, static_cast<uint32_t>(data.size()));
    std::string body = type + data;
    out += body;
    bigEndian(out, stbiw__crc32(reinterpret_cast<unsigned char*>(body.data()), static_cast<int>(body.size())));
}

} // namespace

bool decodePaintPng(const std::string& png, char kind, PaintImage& out) {
    if (png.size() > INT_MAX) return false;
    const auto* bytes = reinterpret_cast<const stbi_uc*>(png.data());
    int w = 0, h = 0, channels = 0;
    void* pixels = kind == 'h' ? static_cast<void*>(stbi_load_16_from_memory(bytes, static_cast<int>(png.size()), &w, &h, &channels, 1))
                               : static_cast<void*>(stbi_load_from_memory(bytes, static_cast<int>(png.size()), &w, &h, &channels, 4));
    const bool ok = pixels && w == h && w >= 2;
    if (ok) {
        const size_t n = static_cast<size_t>(w);
        out.size = static_cast<uint32_t>(w);
        out.samples.resize(n * n);
        for (size_t z = 0; z < n; ++z) // the picture's top row is the last one
            for (size_t x = 0; x < n; ++x) {
                const size_t from = (n - 1 - z) * n + x;
                uint32_t v;
                if (kind == 'h') {
                    v = static_cast<const stbi_us*>(pixels)[from];
                } else {
                    const stbi_uc* p = static_cast<const stbi_uc*>(pixels) + from * 4;
                    v = p[0] | (static_cast<uint32_t>(p[1]) << 8) | (static_cast<uint32_t>(p[2]) << 16) | (static_cast<uint32_t>(p[3]) << 24);
                }
                out.samples[z * n + x] = v;
            }
    }
    if (pixels) stbi_image_free(pixels);
    return ok;
}

std::string encodePaintPng(const PaintImage& image, char kind) {
    const uint32_t n = image.size;
    const uint64_t bytes = static_cast<uint64_t>(n) * (static_cast<uint64_t>(n) * (kind == 'h' ? 2 : 4) + 1);
    if (!image.valid() || bytes > INT_MAX / 3) return {}; // stb counts in int, and its output buffer doubles as it grows
    std::string raw, out;
    raw.reserve(static_cast<size_t>(bytes));
    for (uint32_t row = 0; row < n; ++row) {
        if (kind == 'h') raw += '\0'; // no filter
        for (uint32_t x = 0; x < n; ++x) {
            const uint32_t v = image.samples[static_cast<size_t>(n - 1 - row) * n + x];
            if (kind == 'h') {
                raw += static_cast<char>(v >> 8);
                raw += static_cast<char>(v & 255u);
            } else {
                for (int shift = 0; shift < 32; shift += 8) raw += static_cast<char>((v >> shift) & 255u);
            }
        }
    }
    if (kind != 'h') {
        stbi_write_png_to_func([](void* to, void* data, int size) { static_cast<std::string*>(to)->append(static_cast<const char*>(data), static_cast<size_t>(size)); },
                               &out, static_cast<int>(n), static_cast<int>(n), 4, raw.data(), static_cast<int>(n * 4));
        return out;
    }
    int length = 0; // stb writes 8 bits a channel only, so the chunks of a 16-bit picture are put together here
    unsigned char* packed = stbi_zlib_compress(reinterpret_cast<unsigned char*>(raw.data()), static_cast<int>(raw.size()), &length, 8);
    if (!packed) return {};
    out = "\x89PNG\r\n\x1A\n";
    std::string header;
    bigEndian(header, n);
    bigEndian(header, n);
    header += std::string("\x10\0\0\0\0", 5); // 16 bits, gray, deflate, filters by row, not interlaced
    chunk(out, "IHDR", header);
    chunk(out, "IDAT", std::string(reinterpret_cast<const char*>(packed), static_cast<size_t>(length)));
    chunk(out, "IEND", {});
    std::free(packed);
    return out;
}

std::string assetsFolderOf(const std::string& file) {
    std::error_code ec;
    std::filesystem::path p = std::filesystem::absolute(pathOf(file), ec).lexically_normal().parent_path();
    for (; !ec && p.has_relative_path(); p = p.parent_path())
        if (p.filename() == "assets") return utf8Of(p);
    return {};
}

SessionFiles::SessionFiles(std::string assets, std::string scene) : m_assets(std::move(assets)), m_scene(std::move(scene)) {
    if (m_scene.empty()) return;
    m_target = assetsFolderOf(m_scene);
    if (m_target.empty()) m_target = m_scene + ".assets";
}

bool SessionFiles::read(const std::string& file, char kind, PaintedFiles::Base& out) const {
    std::string bytes;
    if (m_assets.empty() || !safeAssetPath(file) || !readFile(joinPath(m_assets, file), bytes)) return false;
    return kind == 't' ? readScatterFile(bytes, out.items) : decodePaintPng(bytes, kind, out.image);
}

void SessionFiles::problem(const std::string& file, const std::string& text, std::vector<std::string>& problems) {
    std::string& last = m_problems[file];
    if (last == text) return;
    last = text;
    problems.push_back(text);
}

bool SessionFiles::write(const std::string& path, const std::string& bytes, std::vector<std::string>& problems) {
    if (bytes.empty() || !writeFile(path, bytes)) {
        problem(path, "cannot save " + path, problems);
        return false;
    }
    m_problems.erase(path);
    return true;
}

bool SessionFiles::save(Server& server, std::vector<std::string>& problems) {
    if (m_scene.empty()) return true;
    bool ok = true;
    if (std::string text = server.doc().text(); text != m_sceneText) {
        if (write(m_scene, text, problems)) m_sceneText = std::move(text);
        else ok = false;
    }

    for (const PaintedFiles::File& f : server.painted().files()) {
        uint64_t& saved = m_saved[{f.path, f.kind}];
        if (f.changes == saved) continue;
        std::string bytes;
        PaintImage image;
        std::vector<ScatterItem> items;
        if (f.kind == 't' ? server.painted().items(f.path, items) : server.painted().image(f.path, f.kind, image)) {
            bytes = f.kind == 't' ? scatterFileText(items) : encodePaintPng(image, f.kind);
        } else {
            problem(f.path, f.state == PaintedFiles::State::OtherBase
                                ? f.path + " is not saved here: the editors paint on another version of it. Save it in an editor"
                                : f.path + " is not saved here: the server does not have the file. Save it in an editor",
                    problems);
            continue;
        }
        if (f.kind == 't' && !endsWith(f.path, ".scatter")) { // a guest names the file: only what an editor would write there
            problem(f.path, f.path + " is not saved: not a .scatter file", problems);
            continue;
        }
        if (f.kind != 't' && bytes.empty()) { // never an empty file over a map
            problem(f.path, f.path + " is not saved: the map is too large for this server", problems);
            ok = false;
            continue;
        }
        if (!write(joinPath(m_target, f.path), bytes, problems)) {
            ok = false;
            continue;
        }
        saved = f.changes;
        server.painted().saved(f.path, f.kind);
    }

    for (const auto& [file, table] : server.tables()) {
        const uint64_t changes = server.tableChanges(file);
        uint64_t& saved = m_saved[{file, 'T'}];
        if (changes == saved) continue;
        if (!endsWith(file, ".table") && !endsWith(file, ".tuning")) {
            problem(file, file + " is not saved: not a .table or .tuning file", problems);
            continue;
        }
        if (write(joinPath(m_target, file), table.text(), problems)) saved = changes;
        else ok = false;
    }
    return ok;
}

} // namespace mkcontract::coedit
