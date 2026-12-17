// Per-layer custom G-code text: the resolver and its UTF-8 / line helpers
// (plan 2026-12-16-plate-custom-gcode-at-layer, section 3). Declared in
// project_ops.hpp.

#include "exceptions.hpp"
#include "project_ops.hpp"

#include "libslic3r/Config.hpp"                  // unescape_string_cstyle
#include "libslic3r/GCode/GCodeProcessor.hpp"    // contains_reserved_tags

#include <boost/algorithm/string/predicate.hpp>
#include <boost/filesystem.hpp>
#include <boost/nowide/convert.hpp>
#include <boost/nowide/fstream.hpp>

#include <cctype>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <stdexcept>
#include <string>
#include <vector>

namespace bambu_cli {

namespace {

// File reads stop one byte past this: a longer file is refused.
constexpr std::size_t kMaxGCodeFileBytes = 64 * 1024;

bool is_cont(unsigned char b, unsigned char lo = 0x80, unsigned char hi = 0xBF) {
    return b >= lo && b <= hi;
}

// Decode the UTF-8 sequence at s[i], strictly (Unicode Table 3-7: no
// overlong forms, no surrogates, nothing above U+10FFFF). On success returns
// the code point and sets <len> to its byte length. On failure returns -1
// and sets <len> to the length of the maximal invalid subpart (>= 1), the
// unit one U+FFFD replaces.
std::int32_t decode_utf8(const std::string& s, std::size_t i, std::size_t& len) {
    const auto at = [&](std::size_t k) -> unsigned char {
        return i + k < s.size() ? static_cast<unsigned char>(s[i + k]) : 0;
    };
    const unsigned char b0 = at(0);
    if (b0 < 0x80) { len = 1; return b0; }
    int need = 0;
    unsigned char lo = 0x80, hi = 0xBF;
    std::int32_t cp = 0;
    if (b0 >= 0xC2 && b0 <= 0xDF)      { need = 1; cp = b0 & 0x1F; }
    else if (b0 == 0xE0)               { need = 2; cp = b0 & 0x0F; lo = 0xA0; }
    else if (b0 >= 0xE1 && b0 <= 0xEC) { need = 2; cp = b0 & 0x0F; }
    else if (b0 == 0xED)               { need = 2; cp = b0 & 0x0F; hi = 0x9F; }
    else if (b0 >= 0xEE && b0 <= 0xEF) { need = 2; cp = b0 & 0x0F; }
    else if (b0 == 0xF0)               { need = 3; cp = b0 & 0x07; lo = 0x90; }
    else if (b0 >= 0xF1 && b0 <= 0xF3) { need = 3; cp = b0 & 0x07; }
    else if (b0 == 0xF4)               { need = 3; cp = b0 & 0x07; hi = 0x8F; }
    else { len = 1; return -1; }
    for (int k = 1; k <= need; ++k) {
        const unsigned char b = at(static_cast<std::size_t>(k));
        const bool ok = i + static_cast<std::size_t>(k) < s.size() &&
                        (k == 1 ? is_cont(b, lo, hi) : is_cont(b));
        if (!ok) { len = static_cast<std::size_t>(k); return -1; }
        cp = (cp << 6) | (b & 0x3F);
    }
    len = static_cast<std::size_t>(need) + 1;
    return cp;
}

// 1-based line of byte offset <pos> (lines end at LF; the text is normalized).
int line_of(const std::string& s, std::size_t pos) {
    int line = 1;
    for (std::size_t k = 0; k < pos && k < s.size(); ++k)
        if (s[k] == '\n') ++line;
    return line;
}

std::string read_gcode_file(const std::string& path) {
    // A directory opens as a stream on POSIX and reads as empty: refuse it
    // as missing. The path is widened, so this holds without the UTF-8
    // locale main() imbues.
    boost::system::error_code ec;
    if (boost::filesystem::is_directory(boost::filesystem::path(boost::nowide::widen(path)), ec))
        throw FileNotFoundError("G-code file not found (a directory): " + path);
    boost::nowide::ifstream in(path, std::ios::in | std::ios::binary);
    if (!in)
        throw FileNotFoundError("G-code file not found: " + path);
    std::string data(kMaxGCodeFileBytes + 1, '\0');
    in.read(&data[0], static_cast<std::streamsize>(data.size()));
    if (in.bad())
        throw FileNotFoundError("cannot read G-code file: " + path);
    data.resize(static_cast<std::size_t>(in.gcount()));
    if (data.size() > kMaxGCodeFileBytes)
        throw std::invalid_argument("G-code file " + path +
                                    " is larger than 64 KiB; give the text for one layer");
    if (data.compare(0, 2, "\xFF\xFE") == 0 || data.compare(0, 2, "\xFE\xFF") == 0)
        throw std::invalid_argument("G-code file " + path +
                                    " is UTF-16 text; save it as UTF-8");
    if (data.compare(0, 3, "\xEF\xBB\xBF") == 0) data.erase(0, 3);
    return data;
}

// CRLF and lone CR -> LF; trailing spaces, tabs and LFs removed.
std::string normalize(const std::string& raw) {
    std::string out;
    out.reserve(raw.size());
    for (std::size_t i = 0; i < raw.size(); ++i) {
        if (raw[i] == '\r') {
            out += '\n';
            if (i + 1 < raw.size() && raw[i + 1] == '\n') ++i;
        } else {
            out += raw[i];
        }
    }
    while (!out.empty() && (out.back() == ' ' || out.back() == '\t' || out.back() == '\n'))
        out.pop_back();
    return out;
}

std::vector<std::string> split_lines(const std::string& t) {
    std::vector<std::string> lines;
    std::size_t start = 0;
    for (;;) {
        const std::size_t nl = t.find('\n', start);
        lines.push_back(t.substr(start, nl == std::string::npos ? std::string::npos : nl - start));
        if (nl == std::string::npos) return lines;
        start = nl + 1;
    }
}

// Whether Bambu Studio's slicer reads <line> as one of its own markers or
// commands rather than passing it to the printer untouched:
//   - GCodeProcessor (GCodeProcessor.cpp process_gcode_line, process_tags):
//     a comment line starting with a ReservedTags or CustomTags entry, or
//     with one of the other markers it acts on (Z_HEIGHT, object labels,
//     PA line calibration), or ";V<G/M/T code>", which it runs as a command
//     (";VM400 U1" would count a pause the printer never makes);
//   - GCodeEditor (GCodeEditor.cpp parse_layer_gcode), the post-processor
//     every layer's G-code passes through: its ";_..." markers, its
//     object / cooling-node / slow-down comments, and the markers it looks
//     for anywhere in a line.
// The processor only reads a comment at the very start of a line (its
// tags start with a space: ";CHANGE_LAYER" and " ; CHANGE_LAYER" are
// plain comments to it).
bool is_slicer_marker(const std::string& line) {
    using boost::starts_with;
    using boost::contains;
    using Slic3r::GCodeProcessor;
    if (line.size() > 2 && line[0] == ';') {
        std::vector<std::string> found;
        if (GCodeProcessor::contains_reserved_tags(line, 1, found)) return true;
        const std::string c = line.substr(1);
        for (int i = 0; i <= static_cast<int>(GCodeProcessor::CustomETags::FilamentChangeGCodeEnd); ++i)
            if (starts_with(c, GCodeProcessor::custom_tags(
                                   static_cast<GCodeProcessor::CustomETags>(i))))
                return true;
        for (const char* tag : {" Z_HEIGHT:", " start printing object",
                                " stop printing object", " PA_LINE_CALIBRATION_"})
            if (starts_with(c, tag)) return true;
        if ((c[0] == 'V' || c[0] == 'v') && c[1] != '\0' &&
            std::strchr("GMTgmt", c[1]) != nullptr &&
            std::isdigit(static_cast<unsigned char>(c[2])))
            return true;
        if (c[0] == '_') return true;
        for (const char* tag : {" Slow Down Start", " Slow Down End", " OBJECT_ID: ",
                                " COOLING_NODE: "})
            if (starts_with(c, tag)) return true;
    }
    for (const char* tag : {";_EXTRUDE_SET_SPEED", ";_EXTERNAL_PERIMETER", ";_WIPE",
                            ";not reset fan", ";set fan changing filament",
                            ";not set fan changing filament"})
        if (contains(line, tag)) return true;
    return false;
}

// The command word of <line>, upper-cased, without leading blanks and the
// comment: "  g91 ; rel" -> "G91".
std::string command_of(const std::string& line) {
    std::size_t i = 0;
    while (i < line.size() && (line[i] == ' ' || line[i] == '\t')) ++i;
    std::string cmd;
    for (; i < line.size() && line[i] != ' ' && line[i] != '\t' && line[i] != ';'; ++i)
        cmd += static_cast<char>(std::toupper(static_cast<unsigned char>(line[i])));
    return cmd;
}

// GCodeEditor reads every "G0 " .. "G3 " line as an absolute move. A line
// with an F word whose feedrate is already set gets its F removed, or is
// dropped whole when its length, worked out from absolute coordinates, is
// zero (GCodeEditor.cpp write_layer_gcode). After G91 that length is wrong,
// so a real relative move can vanish: "G91 / G1 Z100 F600" is dropped when
// the nozzle happens to be at Z 100 and F600 is set. A move without F, or
// a "G1 F600" line on its own, is never at risk. Returns the 1-based line
// of the first relative move with both an axis and an F word, or 0.
int first_relative_move_with_feedrate(const std::vector<std::string>& lines) {
    bool relative = false;
    for (std::size_t n = 0; n < lines.size(); ++n) {
        const std::string& line = lines[n];
        const std::string cmd = command_of(line);
        if (cmd == "G90") relative = false;
        else if (cmd == "G91") relative = true;
        if (!relative) continue;
        if (!(boost::starts_with(line, "G0 ") || boost::starts_with(line, "G1 ") ||
              boost::starts_with(line, "G2 ") || boost::starts_with(line, "G3 ")))
            continue;
        bool axis = false, feed = false;
        std::size_t i = 3;
        for (;;) {
            while (i < line.size() && (line[i] == ' ' || line[i] == '\t')) ++i;
            if (i >= line.size() || line[i] == ';') break;
            if (line[i] == 'X' || line[i] == 'Y' || line[i] == 'Z') axis = true;
            if (line[i] == 'F') feed = true;
            while (i < line.size() && line[i] != ' ' && line[i] != '\t') ++i;
        }
        if (axis && feed) return static_cast<int>(n) + 1;
    }
    return 0;
}

void check_text(const std::string& t) {
    if (t.empty())
        throw std::invalid_argument("the custom G-code is empty");
    for (std::size_t i = 0; i < t.size();) {
        std::size_t len = 1;
        const std::int32_t cp = decode_utf8(t, i, len);
        if (cp < 0)
            throw std::invalid_argument("the custom G-code is not valid UTF-8 (line " +
                                        std::to_string(line_of(t, i)) + ")");
        if (cp == 0xFFFE || cp == 0xFFFF) {
            char buf[16];
            std::snprintf(buf, sizeof(buf), "U+%04X", static_cast<unsigned>(cp));
            throw std::invalid_argument(std::string("the custom G-code contains ") + buf +
                                        ", which a 3MF file cannot store (line " +
                                        std::to_string(line_of(t, i)) + ")");
        }
        i += len;
    }
    for (std::size_t i = 0; i < t.size(); ++i) {
        const unsigned char c = static_cast<unsigned char>(t[i]);
        if (c < 0x20 && c != '\t' && c != '\n') {
            char buf[8];
            std::snprintf(buf, sizeof(buf), "0x%02X", static_cast<unsigned>(c));
            throw std::invalid_argument(std::string("the custom G-code contains control "
                                                    "character ") + buf + " (line " +
                                        std::to_string(line_of(t, i)) +
                                        "); only tab and newline are allowed");
        }
    }
    if (t.size() > kMaxCustomGCodeBytes)
        throw std::invalid_argument(
            "the custom G-code is " + std::to_string(t.size()) + " bytes; the limit is " +
            std::to_string(kMaxCustomGCodeBytes) +
            ", the size of Bambu Studio's custom G-code editor");
    const std::vector<std::string> lines = split_lines(t);
    std::string list;
    int listed = 0;
    for (const std::string& line : lines) {
        if (listed == 5) break;
        if (!is_slicer_marker(line)) continue;
        if (!list.empty()) list += ", ";
        list += line;
        ++listed;
    }
    if (listed > 0)
        throw std::invalid_argument(
            "the custom G-code has lines Bambu Studio's slicer reads as its own markers "
            "or commands: " + list);
    if (const int n = first_relative_move_with_feedrate(lines))
        throw std::invalid_argument(
            "the custom G-code has a relative move with a feedrate (line " +
            std::to_string(n) + ": " + lines[static_cast<std::size_t>(n) - 1] +
            "); Bambu Studio's G-code post-processor can drop such a line. Set the "
            "feedrate on its own line first (G1 F600) and leave F off the moves");
}

} // namespace

std::string resolve_custom_gcode(const CustomGCodeSource& src) {
    if (src.text && src.file)
        throw std::invalid_argument("give --gcode or --gcode-file, not both");
    if (!src.text && !src.file)
        throw std::invalid_argument("give --gcode or --gcode-file");
    std::string raw;
    if (src.text) {
        if (!src.unescape)
            raw = *src.text;
        else if (!Slic3r::unescape_string_cstyle(*src.text, raw))
            throw std::invalid_argument(
                "--gcode ends with a lone backslash; write \\\\ for a backslash");
    } else {
        raw = read_gcode_file(*src.file);
    }
    std::string text = normalize(raw);
    check_text(text);
    return text;
}

std::string sanitize_utf8(const std::string& s) {
    std::string out;
    out.reserve(s.size());
    for (std::size_t i = 0; i < s.size();) {
        std::size_t len = 1;
        if (decode_utf8(s, i, len) < 0) out += "\xEF\xBF\xBD";
        else                            out.append(s, i, len);
        i += len;
    }
    return out;
}

GCodeTextSummary summarize_gcode_text(const std::string& s) {
    std::size_t end = s.size();
    while (end > 0 && (s[end - 1] == '\n' || s[end - 1] == '\r')) --end;
    GCodeTextSummary r;
    std::size_t i = 0;
    while (i < end && s[i] != '\n' && s[i] != '\r') ++i;
    r.first_line = s.substr(0, i);
    while (i < end) {
        if (s[i] == '\r' && i + 1 < end && s[i + 1] == '\n') ++i;
        if (s[i] == '\n' || s[i] == '\r') ++r.more_lines;
        ++i;
    }
    return r;
}

} // namespace bambu_cli
