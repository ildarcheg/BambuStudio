#ifdef _WIN32
// Before every other header: some libslic3r headers define NOGDI.
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#endif

#include "text_font.hpp"

#include "exceptions.hpp"

#include "libslic3r/Emboss.hpp"

#include <boost/algorithm/string/predicate.hpp>
#include <boost/nowide/convert.hpp>
#include <boost/nowide/fstream.hpp>

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <iterator>
#include <map>

namespace bambu_cli {

namespace {

// Big-endian reads that fail instead of leaving the buffer.
class Reader {
public:
    explicit Reader(const std::vector<unsigned char>& d) : m_d(d) {}
    bool has(size_t pos, size_t len) const { return pos <= m_d.size() && len <= m_d.size() - pos; }
    std::optional<uint32_t> u16(size_t pos) const {
        if (!has(pos, 2)) return std::nullopt;
        return (uint32_t(m_d[pos]) << 8) | m_d[pos + 1];
    }
    std::optional<uint32_t> u32(size_t pos) const {
        if (!has(pos, 4)) return std::nullopt;
        return (uint32_t(m_d[pos]) << 24) | (uint32_t(m_d[pos + 1]) << 16) |
               (uint32_t(m_d[pos + 2]) << 8) | m_d[pos + 3];
    }
private:
    const std::vector<unsigned char>& m_d;
};

struct Table { size_t offset = 0, length = 0; };

constexpr uint32_t tag(char a, char b, char c, char d) {
    return (uint32_t(static_cast<unsigned char>(a)) << 24) | (uint32_t(static_cast<unsigned char>(b)) << 16) |
           (uint32_t(static_cast<unsigned char>(c)) << 8) | static_cast<unsigned char>(d);
}

// Table directory of the font at <start>, every table checked against the file.
std::optional<std::map<uint32_t, Table>> read_tables(const std::vector<unsigned char>& data, size_t start) {
    const Reader r(data);
    const auto   version = r.u32(start);
    if (!version) return std::nullopt;
    if (*version != 0x00010000 && *version != tag('t', 'r', 'u', 'e') && *version != tag('O', 'T', 'T', 'O'))
        return std::nullopt;
    const auto count = r.u16(start + 4);
    if (!count) return std::nullopt;

    std::map<uint32_t, Table> tables;
    for (uint32_t i = 0; i < *count; ++i) {
        const size_t rec    = start + 12 + size_t(16) * i;
        const auto   name   = r.u32(rec);
        const auto   offset = r.u32(rec + 8);
        const auto   length = r.u32(rec + 12);
        if (!name || !offset || !length || !r.has(*offset, *length)) return std::nullopt;
        tables[*name] = Table{*offset, *length};
    }
    for (uint32_t needed : {tag('c', 'm', 'a', 'p'), tag('h', 'e', 'a', 'd'), tag('h', 'h', 'e', 'a'),
                            tag('h', 'm', 't', 'x'), tag('m', 'a', 'x', 'p'), tag('n', 'a', 'm', 'e')})
        if (tables.count(needed) == 0) return std::nullopt;
    const bool truetype = tables.count(tag('g', 'l', 'y', 'f')) != 0 && tables.count(tag('l', 'o', 'c', 'a')) != 0;
    if (!truetype && tables.count(tag('C', 'F', 'F', ' ')) == 0) return std::nullopt;
    return tables;
}

// The first font's tables. In a collection every font is checked, because
// Emboss::create_font_file reads them all.
std::optional<std::map<uint32_t, Table>> read_first_font(const std::vector<unsigned char>& data) {
    const Reader r(data);
    const auto   head = r.u32(0);
    if (!head) return std::nullopt;
    if (*head != tag('t', 't', 'c', 'f')) return read_tables(data, 0);
    const auto count = r.u32(8);
    if (!count || *count == 0) return std::nullopt;
    std::optional<std::map<uint32_t, Table>> first;
    for (uint32_t i = 0; i < *count; ++i) {
        const auto start  = r.u32(size_t(12) + size_t(4) * i);   // fails at the end of the file
        auto       tables = start ? read_tables(data, *start) : std::nullopt;
        if (!tables) return std::nullopt;
        if (i == 0) first = std::move(tables);
    }
    return first;
}

// UTF-16BE -> UTF-8.
std::string decode_utf16be(const std::vector<unsigned char>& data, size_t pos, size_t len) {
    std::string out;
    auto unit = [&](size_t i) { return (uint32_t(data[pos + i]) << 8) | data[pos + i + 1]; };
    for (size_t i = 0; i + 1 < len; i += 2) {
        uint32_t c = unit(i);
        if (c >= 0xD800 && c < 0xDC00 && i + 3 < len) {
            c = 0x10000 + ((c - 0xD800) << 10) + (unit(i + 2) - 0xDC00);
            i += 2;
        }
        if (c < 0x80) out += static_cast<char>(c);
        else if (c < 0x800) { out += static_cast<char>(0xC0 | (c >> 6)); out += static_cast<char>(0x80 | (c & 0x3F)); }
        else if (c < 0x10000) {
            out += static_cast<char>(0xE0 | (c >> 12)); out += static_cast<char>(0x80 | ((c >> 6) & 0x3F));
            out += static_cast<char>(0x80 | (c & 0x3F));
        } else {
            out += static_cast<char>(0xF0 | (c >> 18)); out += static_cast<char>(0x80 | ((c >> 12) & 0x3F));
            out += static_cast<char>(0x80 | ((c >> 6) & 0x3F)); out += static_cast<char>(0x80 | (c & 0x3F));
        }
    }
    return out;
}

// A Mac Roman name. Empty if it lies outside the data or isn't plain ASCII.
std::string read_mac_name(const std::vector<unsigned char>& data, size_t pos, size_t len) {
    if (!Reader(data).has(pos, len)) return {};
    const std::string name(data.begin() + pos, data.begin() + pos + len);
    return std::all_of(name.begin(), name.end(), [](char c) { return c >= 0x20 && c < 0x7F; }) ? name : std::string();
}

[[noreturn]] void throw_not_a_font(const std::string& path) {
    throw BadConfigError("font file is not a usable TrueType or OpenType font: " + path);
}

std::string code_point_name(uint32_t c) {
    char buf[16];
    std::snprintf(buf, sizeof(buf), "U+%04X", static_cast<unsigned>(c));
    return buf;
}

#ifdef _WIN32

// The font GDI selects for <face> at regular weight, as wxWidgets asks for it
// (wxFontInfo().FaceName(face), then the HFONT) in GLGizmoText::select_facename.
struct GdiFont {
    HFONT        font = nullptr;
    std::wstring selected;   // the face GDI really gives

    explicit GdiFont(const std::wstring& face) {
        font = ::CreateFontW(-13, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS,
                             CLIP_DEFAULT_PRECIS, PROOF_QUALITY, DEFAULT_PITCH | FF_DONTCARE, face.c_str());
        if (font == nullptr) return;
        if (HDC dc = ::CreateCompatibleDC(nullptr)) {
            const HGDIOBJ previous = ::SelectObject(dc, font);
            wchar_t name[LF_FULLFACESIZE] = {};
            if (::GetTextFaceW(dc, LF_FULLFACESIZE, name) > 0) selected = name;
            ::SelectObject(dc, previous);
            ::DeleteDC(dc);
        }
    }
    ~GdiFont() { if (font != nullptr) ::DeleteObject(font); }
    GdiFont(const GdiFont&) = delete;
    GdiFont& operator=(const GdiFont&) = delete;

    // GDI silently substitutes a font it doesn't have.
    bool is(const std::wstring& face) const {
        return font != nullptr && !face.empty() &&
               ::CompareStringOrdinal(selected.c_str(), -1, face.c_str(), -1, TRUE) == CSTR_EQUAL;
    }
};

#endif // _WIN32

std::optional<bool> is_face_installed(const std::string& face) {
#ifdef _WIN32
    const std::wstring wide = boost::nowide::widen(face);
    return GdiFont(wide).is(wide);
#else
    (void) face;
    return std::nullopt;
#endif
}

} // namespace

std::optional<FaceNames> read_face_names(const std::vector<unsigned char>& data) {
    const auto tables = read_first_font(data);
    if (!tables) return std::nullopt;

    const Reader r(data);
    const Table  name    = tables->at(tag('n', 'a', 'm', 'e'));
    const auto   count   = r.u16(name.offset + 2);
    const auto   strings = r.u16(name.offset + 4);
    if (!count || !strings) return std::nullopt;

    FaceNames   out;
    bool        family_english = false, style_english = false;
    std::string mac_family, mac_style;
    for (uint32_t i = 0; i < *count; ++i) {
        const size_t rec      = name.offset + 6 + size_t(12) * i;
        const auto   platform = r.u16(rec), encoding = r.u16(rec + 2), language = r.u16(rec + 4), id = r.u16(rec + 6);
        const auto   length = r.u16(rec + 8), offset = r.u16(rec + 10);
        if (!platform || !encoding || !language || !id || !length || !offset) return std::nullopt;
        if (*id != 1 && *id != 2) continue;
        const size_t pos = name.offset + *strings + *offset;
        if (*platform == 1 && *encoding == 0 && *language == 0) {   // Macintosh, Roman, English
            std::string& mac = *id == 1 ? mac_family : mac_style;
            if (mac.empty()) mac = read_mac_name(data, pos, *length);
        }
        if (*platform != 3) continue;   // Windows names, UTF-16BE
        if (!r.has(pos, *length)) return std::nullopt;
        const std::string value   = decode_utf16be(data, pos, *length);
        const bool        english = (*language & 0x3FF) == 0x09;
        if (*id == 1) {
            out.all_families.push_back(value);
            if (out.family.empty() || (english && !family_english)) { out.family = value; family_english = english; }
        } else if (out.style.empty() || (english && !style_english)) {
            out.style = value; style_english = english;
        }
    }
    if (out.family.empty()) {
        // Many of macOS's own fonts have Macintosh names only, and macOS lists
        // them by those.
        if (mac_family.empty()) return std::nullopt;
        out.family = mac_family;
        out.all_families.push_back(mac_family);
        if (out.style.empty()) out.style = mac_style;
    }

    if (out.style.empty()) {
        // No style name: fall back to head.macStyle (bit 0 bold, bit 1 italic).
        const auto mac = r.u16(tables->at(tag('h', 'e', 'a', 'd')).offset + 44);
        if (!mac) return std::nullopt;
        out.regular = (*mac & 3) == 0;
    } else {
        out.regular = !boost::icontains(out.style, "bold") && !boost::icontains(out.style, "italic") &&
                      !boost::icontains(out.style, "oblique");
    }
    return out;
}

LoadedFont load_installed_font(const std::string& face) {
#ifdef _WIN32
    const std::wstring wide = boost::nowide::widen(face);
    const GdiFont      gdi(wide);
    if (!gdi.is(wide)) {
        std::string msg = "font '" + face + "' is not installed";
        if (!face.empty() && !gdi.selected.empty())
            msg += " (Windows would use '" + boost::nowide::narrow(gdi.selected) + "' instead)";
        throw BadConfigError(msg + "; give the face name as Bambu Studio lists it, or use --font-file");
    }
    const std::string selected = boost::nowide::narrow(gdi.selected);

    std::shared_ptr<const Slic3r::Emboss::FontFile> file =
        Slic3r::Emboss::create_font_file(static_cast<void*>(gdi.font));
    const auto names = file ? read_face_names(*file->data) : std::nullopt;
    if (!names)
        throw BadConfigError("font '" + selected + "' is not a usable TrueType or OpenType font");

    // The tool never sets a collection number, so it draws with the first font.
    const bool first = std::any_of(names->all_families.begin(), names->all_families.end(), [&](const std::string& f) {
        const std::wstring w = boost::nowide::widen(f);
        return ::CompareStringOrdinal(w.c_str(), -1, gdi.selected.c_str(), -1, TRUE) == CSTR_EQUAL;
    });
    if (!first)
        throw BadConfigError("font '" + selected + "' is not the first font of its collection file; Bambu Studio "
                             "would draw '" + names->family + "' instead");
    return {std::move(file), selected, true};
#else
    throw BadConfigError("can't look up the font '" + face + "' by name on this system; use --font-file");
#endif
}

LoadedFont load_font_file(const std::string& path) {
    boost::nowide::ifstream in(path, std::ios::binary);
    if (!in) throw FileNotFoundError("font file not found or not readable: " + path);
    auto data = std::make_unique<std::vector<unsigned char>>(std::istreambuf_iterator<char>(in),
                                                            std::istreambuf_iterator<char>());
    const auto names = read_face_names(*data);
    if (!names) throw_not_a_font(path);
    if (!names->regular)
        throw BadConfigError("font file is the " + names->style + " style of '" + names->family +
                             "'; Bambu Studio would draw the regular one at the first edit. Use the regular "
                             "file: " + path);
    FontFilePtr file = Slic3r::Emboss::create_font_file(std::move(data));
    if (!file) throw_not_a_font(path);
    return {std::move(file), names->family, is_face_installed(names->family)};
}

void check_glyphs(const FontFilePtr& file, const std::string& text, const std::string& face) {
    // Coarse outlines are enough to see whether there is one.
    const float        flatness = static_cast<float>(file->infos.front().ascent) / 20.f;
    const std::wstring wide     = boost::nowide::widen(text);
    for (size_t i = 0; i < wide.size(); ++i) {
        uint32_t c = static_cast<uint32_t>(wide[i]);
        if (c == ' ' || c == '\n') continue;
        if (c >= 0xD800 && c < 0xDC00 && i + 1 < wide.size())   // Windows: a surrogate pair
            c = 0x10000 + ((c - 0xD800) << 10) + (static_cast<uint32_t>(wide[++i]) - 0xDC00);
        // The tool looks letters up one wchar_t at a time, so on Windows it can
        // never draw a character that needs two.
        bool drawable = c <= 0xFFFF;
        if (drawable) {
            const auto glyph = Slic3r::Emboss::letter2glyph(*file, 0, static_cast<int>(c), flatness);
            drawable = glyph.has_value() && !glyph->shape.empty();
        }
        if (!drawable)
            throw BadConfigError("font '" + face + "' can't draw the character " + code_point_name(c));
    }
}

} // namespace bambu_cli
