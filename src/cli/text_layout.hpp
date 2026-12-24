#pragma once

// The letters of a text object, exactly as Bambu Studio's Text tool lays them
// out, and the matrix that places them.
//
// The glyph outlines come from libslic3r (Emboss::text2vshapes). The tool
// arranges them in GUI code the CLI can't link, so that arithmetic is copied
// here. docs/cli/porting.md, "Copied from the GUI", lists the originals to
// compare at every port; fixtures/text holds files the tool itself saved.

#include "text_font.hpp"

#include "libslic3r/Geometry.hpp"
#include "libslic3r/Model.hpp"
#include "libslic3r/TriangleMesh.hpp"

#include <string>

namespace bambu_cli {

// Same order as FontProp::HorizontalAlign / VerticalAlign.
enum class TextHAlign { Left, Center, Right };
enum class TextVAlign { Top, Middle, Bottom };

// "left" / "center" / "right" and "top" / "middle" / "bottom", as the 3MF
// spells them. Throw std::invalid_argument for anything else.
TextHAlign parse_text_halign(const std::string& name);
TextVAlign parse_text_valign(const std::string& name);

struct TextStyle {
    double     size_mm      = 10.;   // Bambu Studio's font size
    double     thickness_mm = 2.;
    double     char_gap_mm  = 0.;
    double     line_gap_mm  = 0.;
    bool       bold         = false;  // the tool's B button: ascent / 4
    bool       italic       = false;  // the tool's I button: skew 0.2
    TextHAlign halign       = TextHAlign::Center;
    TextVAlign valign       = TextVAlign::Middle;
};

// The range the size searches work in; the tool accepts nothing below 1.
constexpr double TEXT_SIZE_MIN = 1.;
constexpr double TEXT_SIZE_MAX = 1000.;

// "\r\n" and "\r" become "\n".
std::string normalize_text(const std::string& text);
// A --text argument: \n is a line break and \\ a backslash; any other
// backslash stays as typed.
std::string unescape_text_option(const std::string& arg);

// Height of a line of text at <size_mm>, without a line gap.
double text_line_height_mm(const FontFilePtr& file, double size_mm);

// The settings as the tool stores them. <text> has "\n" line ends.
Slic3r::TextInfo make_text_info(const FontFilePtr& file, const std::string& face, const std::string& text,
                                const TextStyle& style, double rotate_deg);

// The letters. The mesh origin is the anchor the alignment is measured from:
// never centre this mesh, or the text jumps when it is edited. Its lowest
// point is 0.015 mm below the origin, as in the tool.
Slic3r::TriangleMesh build_text_mesh(const FontFilePtr& file, const Slic3r::TextInfo& info);

// Height of the letters' capital H.
double cap_height_mm(const FontFilePtr& file, const std::string& face, const TextStyle& style);

// The largest size, in steps of 0.01 mm, at which a capital H is at most
// <cap_mm> high / the finished letters fit into <w_mm> x <h_mm>. style.size_mm
// is ignored. Throw std::invalid_argument if not even TEXT_SIZE_MIN fits.
double size_for_cap_height(const FontFilePtr& file, const std::string& face, const TextStyle& style, double cap_mm);
double size_for_box(const FontFilePtr& file, const std::string& face, const std::string& text,
                    const TextStyle& style, double w_mm, double h_mm);

// Scale of the mirrored axis. An exact mirror (1) has three equal singular
// values, and Geometry::Transformation then finds the mirrored axis by
// rounding noise: Bambu Studio's Text tool resizes the text or drops the
// mirror, depending on the angle. Slightly more than 1 makes it certain.
// tests/cli/unit/test_text_edit_replay.cpp shows both.
constexpr double TEXT_MIRROR_SCALE = 1.00001;

// Mirror along the reading direction, then turn counter-clockwise, then move.
Slic3r::Geometry::Transformation text_instance_transformation(const Slic3r::Vec3d& at, double rotate_deg, bool mirror);

// Where one letter goes: at <position>, facing <normal>, its top towards <up>.
Slic3r::Geometry::Transformation text_letter_transformation(const Slic3r::Vec3d& position, const Slic3r::Vec3d& normal,
                                                            const Slic3r::Vec3d& up);

} // namespace bambu_cli
