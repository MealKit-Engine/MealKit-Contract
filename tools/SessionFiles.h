#pragma once

#include "mkcontract/CoeditSession.h"

#include <cstdint>
#include <map>
#include <string>
#include <utility>
#include <vector>

// The files of a co-edit session on disk, for a server without an editor: the scene, the painted files and the tables. Reads the painted files as
// the session finds them (PaintedFiles::BaseReader) and writes what changed. Heightmaps are 16-bit gray PNGs and splat maps RGBA8 PNGs, the
// same bytes MkRender writes.
namespace mkcontract::coedit {

bool decodePaintPng(const std::string& png, char kind, PaintImage& out);
std::string encodePaintPng(const PaintImage& image, char kind);

// "<...>/assets" of a file inside such a folder (the innermost), or ""
std::string assetsFolderOf(const std::string& file);

class SessionFiles {
public:
    // assets: the folder the paths of the session are in ("" = none: painted files can't be read). scene: where the scene is written.
    // Painted files and tables go to the assets folder `scene` is in, or to "<scene>.assets" beside a scene that is in none
    SessionFiles(std::string assets, std::string scene);

    bool read(const std::string& file, char kind, PaintedFiles::Base& out) const;
    // Writes what changed since the last call. false: something could not be written, call again. Problems (one line each) come once per file
    bool save(Server& server, std::vector<std::string>& problems);
    const std::string& target() const { return m_target; }

private:
    bool write(const std::string& path, const std::string& bytes, std::vector<std::string>& problems);
    void problem(const std::string& file, const std::string& text, std::vector<std::string>& problems);

    std::string m_assets, m_scene, m_target;
    std::string m_sceneText;                                  // as last written
    std::map<std::pair<std::string, char>, uint64_t> m_saved; // changes written, by file and kind ('T' = table)
    std::map<std::string, std::string> m_problems;            // the last one of each file
};

} // namespace mkcontract::coedit
