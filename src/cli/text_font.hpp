#pragma once

// The font of a text object: finding it, checking it, reading its names.
//
// Bambu Studio stores only the face name in a project and loads the font by
// that name when the text is edited, at regular weight. So the font used here
// must be the one the Text tool will pick, or the letters change at the first
// edit. Nothing in this file ever replaces a font or a character silently.

#include "libslic3r/EmbossShape.hpp"

#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace bambu_cli {

struct FaceNames {
    std::string              family;          // name ID 1, English if there is one; the Macintosh
                                              // name only if the font has no Windows one
    std::vector<std::string> all_families;    // name ID 1 in every language
    std::string              style;           // name ID 2: "Regular", "Bold", ...
    bool                     regular = true;  // false for a bold / italic / oblique file
};

// Names of the (first) font in <data>. nullopt if <data> is not a complete
// TrueType / OpenType font or collection: bad table directory, a table reaching outside the
// data, or a table missing that drawing needs. stb_truetype, which draws the
// glyphs, checks none of this, so call this before giving it any file.
std::optional<FaceNames> read_face_names(const std::vector<unsigned char>& data);

using FontFilePtr = std::shared_ptr<const Slic3r::Emboss::FontFile>;

struct LoadedFont {
    FontFilePtr         file;
    std::string         face;        // what the project stores
    std::optional<bool> installed;   // on this computer; nullopt = can't tell
};

// The installed font with this face name, as the Text tool loads it (regular
// weight). Windows only: elsewhere it throws and points to --font-file.
// Throws BadConfigError (exit 4) if Windows would substitute another font.
LoadedFont load_installed_font(const std::string& face);

// A font file (UTF-8 path). The face name comes from the file. Throws
// FileNotFoundError (exit 2), or BadConfigError (exit 4) for a file that is
// not a usable font and for a bold or italic one: the tool would draw the
// family's regular font instead at the first edit.
LoadedFont load_font_file(const std::string& path);

// Throws BadConfigError (exit 4), naming the character, if the font can't draw
// every character of <text> (UTF-8). Spaces and '\n' are always fine.
void check_glyphs(const FontFilePtr& file, const std::string& text, const std::string& face);

} // namespace bambu_cli
