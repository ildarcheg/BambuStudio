#include "text_layout.hpp"

#include "libslic3r/Emboss.hpp"

#include <boost/nowide/convert.hpp>

#include <algorithm>
#include <cmath>
#include <memory>
#include <stdexcept>
#include <vector>

namespace bambu_cli {

using Slic3r::FontProp;
using Slic3r::Transform3d;
using Slic3r::TriangleMesh;
using Slic3r::Vec3d;
using Slic3r::Geometry::Transformation;
namespace Emboss = Slic3r::Emboss;

namespace {

// CUR_FONT_VERSION, GLGizmoText.hpp. Below 2.0 the tool treats a text as one
// from an old release and converts it.
constexpr const char* TEXT_TOOL_VERSION = "2.8";
// GLGizmoText.cpp, create_default_styles.
constexpr const char* TEXT_TOOL_STYLE = "Recommend";
// SAFE_SURFACE_OFFSET, EmbossJob.cpp.
constexpr float SURFACE_OFFSET = 0.015f;

// calc_position_points, EmbossJob.cpp: the centres of one line's letters,
// starting from the middle letter. <half> holds half of each letter's advance.
std::vector<double> letter_positions(const std::vector<double>& half, double gap) {
    const int           n = static_cast<int>(half.size()), mid = n / 2;
    std::vector<double> pos(half.size(), 0.);
    const auto step = [&](int a, int b) { return std::max(0., half[a] + gap + half[b]); };
    if (n % 2 == 1) {
        for (int i = 0; i < mid; ++i) {
            pos[mid - 1 - i] = pos[mid - i] - step(mid - i - 1, mid - i);
            pos[mid + 1 + i] = pos[mid + i] + step(mid + i + 1, mid + i);
        }
    } else if (n > 0) {
        pos[mid - 1] = -std::max(0., half[mid - 1] + gap / 2.);
        pos[mid]     = std::max(0., half[mid] + gap / 2.);
        for (int i = 1; i < mid; ++i) {
            pos[mid - 1 - i] = pos[mid - i] - step(mid - i - 1, mid - i);
            pos[mid + i]     = pos[mid + i - 1] + step(mid + i, mid + i - 1);
        }
    }
    return pos;
}

// calc_line_align_shifts, EmbossJob.cpp: how far a line moves so that its
// left edge, middle or right edge is at 0.
double align_shift(const std::vector<double>& pos, const std::vector<double>& half, FontProp::HorizontalAlign align) {
    double left = pos.front() - half.front(), right = pos.front() + half.front();
    for (size_t i = 1; i < pos.size(); ++i) {
        left  = std::min(left, pos[i] - half[i]);
        right = std::max(right, pos[i] + half[i]);
    }
    if (align == FontProp::HorizontalAlign::left) return -left;
    if (align == FontProp::HorizontalAlign::right) return -right;
    return -(left + right) * 0.5;
}

// calc_position_points_by_lines, EmbossJob.cpp: every line is laid out on its
// own. Line heights are already in the glyph shapes.
std::vector<double> text_positions(const Slic3r::EmbossShape& shape, double gap, FontProp::HorizontalAlign align) {
    std::vector<double> half;
    half.reserve(shape.text_cursors.size());
    for (float advance : shape.text_cursors) half.push_back(advance / 2.f);
    std::vector<double> out(half.size(), 0.);
    for (const auto& [first, last] : Emboss::get_line_ranges(shape.shapes_with_ids)) {
        if (first >= last || last > half.size()) continue;
        const std::vector<double> line(half.begin() + first, half.begin() + last);
        const std::vector<double> pos   = letter_positions(line, gap);
        const double              shift = align_shift(pos, line, align);
        for (size_t i = 0; i < pos.size(); ++i) out[first + i] = pos[i] + shift;
    }
    return out;
}

template <typename Fits> double largest_size(Fits fits, const std::string& limit) {
    int lo = static_cast<int>(std::lround(TEXT_SIZE_MIN * 100.));   // hundredths of a mm
    int hi = static_cast<int>(std::lround(TEXT_SIZE_MAX * 100.));
    if (!fits(lo / 100.))
        throw std::invalid_argument("no font size from 1 mm up fits " + limit);
    if (fits(hi / 100.)) return hi / 100.;
    while (hi - lo > 1) {   // fits(lo) && !fits(hi)
        const int mid = lo + (hi - lo) / 2;
        (fits(mid / 100.) ? lo : hi) = mid;
    }
    return lo / 100.;
}

} // namespace

TextHAlign parse_text_halign(const std::string& name) {
    if (name == "left") return TextHAlign::Left;
    if (name == "center") return TextHAlign::Center;
    if (name == "right") return TextHAlign::Right;
    throw std::invalid_argument("bad horizontal alignment '" + name + "' (want left, center or right)");
}

TextVAlign parse_text_valign(const std::string& name) {
    if (name == "top") return TextVAlign::Top;
    if (name == "middle") return TextVAlign::Middle;
    if (name == "bottom") return TextVAlign::Bottom;
    throw std::invalid_argument("bad vertical alignment '" + name + "' (want top, middle or bottom)");
}

std::string normalize_text(const std::string& text) {
    std::string out;
    out.reserve(text.size());
    for (size_t i = 0; i < text.size(); ++i) {
        if (text[i] != '\r') { out += text[i]; continue; }
        out += '\n';
        if (i + 1 < text.size() && text[i + 1] == '\n') ++i;
    }
    return out;
}

std::string unescape_text_option(const std::string& arg) {
    std::string out;
    out.reserve(arg.size());
    for (size_t i = 0; i < arg.size(); ++i) {
        const char next = arg[i] == '\\' && i + 1 < arg.size() ? arg[i + 1] : '\0';
        if (next == 'n') { out += '\n'; ++i; }
        else if (next == '\\') { out += '\\'; ++i; }
        else out += arg[i];
    }
    return out;
}

double text_line_height_mm(const FontFilePtr& file, double size_mm) {
    const auto& info = file->infos.front();
    return (info.ascent - info.descent + info.linegap) * size_mm / info.unit_per_em;
}

// GLGizmoText::get_text_info.
Slic3r::TextInfo make_text_info(const FontFilePtr& file, const std::string& face, const std::string& text,
                                const TextStyle& style, double rotate_deg) {
    const auto& font = file->infos.front();

    FontProp prop(static_cast<float>(style.size_mm));
    prop.face_name = face;
    prop.boldness  = style.bold ? font.ascent / 4.f : 0.f;   // set_default_boldness
    prop.skew      = style.italic ? 0.2f : 0.f;              // update_default_italic
    prop.align     = {static_cast<FontProp::HorizontalAlign>(style.halign),
                      static_cast<FontProp::VerticalAlign>(style.valign)};
    // line_gap_mm_to_font_points; the tool stores no zero gap.
    const int line_gap = static_cast<int>(std::lround(style.line_gap_mm * font.unit_per_em / style.size_mm));
    if (line_gap != 0) prop.line_gap = line_gap;

    Slic3r::TextInfo info;
    info.m_text          = text;
    info.m_font_name     = face;
    info.m_font_version  = TEXT_TOOL_VERSION;
    info.m_font_size     = static_cast<float>(style.size_mm);
    info.m_curr_font_idx = -1;
    info.m_bold          = style.bold;
    info.m_italic        = style.italic;
    info.m_thickness     = static_cast<float>(style.thickness_mm);
    info.m_embeded_depth = 0.f;
    info.m_rotate_angle  = static_cast<float>(rotate_deg);
    info.m_text_gap      = static_cast<float>(style.char_gap_mm);
    info.m_surface_type  = Slic3r::TextInfo::TextType::HORIZONAL;
    info.m_rr.mesh_id    = -1;
    info.text_configuration.text       = text;
    info.text_configuration.style.name = TEXT_TOOL_STYLE;
    info.text_configuration.style.prop = prop;
    return info;
}

// create_all_char_mesh and CreateObjectTextJob, EmbossJob.cpp.
TriangleMesh build_text_mesh(const FontFilePtr& file, const Slic3r::TextInfo& info) {
    FontProp prop   = info.text_configuration.style.prop;
    prop.size_in_mm = info.m_font_size;

    // The glyph cache is keyed by the character alone, but glyphs depend on
    // the size too: start with an empty one every time.
    Emboss::FontFileWithCache font;
    font.font_file = file;
    font.cache     = std::make_shared<Emboss::Glyphs>();

    const std::wstring  text  = boost::nowide::widen(info.m_text);
    const double        scale = Emboss::get_text_shape_scale(prop, *file);
    Slic3r::EmbossShape shape;
    Emboss::text2vshapes(shape, font, text, prop, scale, []() { return false; });

    // calc_project_tran
    const double      depth = (info.m_thickness + info.m_embeded_depth) / scale;
    const Transform3d to_mm(Eigen::Translation<double, 3>(0., 0., static_cast<double>(-SURFACE_OFFSET)) *
                            Eigen::Scaling(scale));
    const Emboss::ProjectTransform project(std::make_unique<Emboss::ProjectZ>(depth), to_mm);

    const std::vector<double> positions = text_positions(shape, info.m_text_gap, prop.align.first);
    TriangleMesh              out;
    for (size_t i = 0; i < shape.shapes_with_ids.size(); ++i) {
        const auto& glyph = shape.shapes_with_ids[i];
        if (glyph.expoly.empty()) continue;   // space or line break
        TriangleMesh letter(Emboss::polygons2model(glyph.expoly, project));
        // calc_mesh_offset: take the glyph's place in the line out of its shape
        letter.translate(-shape.text_absolute_cursors[i] - shape.text_align_offsets[i][0] + shape.text_cursors[i] / 2.f,
                         0.f, 0.f);
        letter.transform(text_letter_transformation(Vec3d(positions[i], 0., 0.), Vec3d::UnitZ(), Vec3d::UnitY())
                             .get_matrix());
        out.merge(letter);
    }
    return out;
}

double cap_height_mm(const FontFilePtr& file, const std::string& face, const TextStyle& style) {
    return build_text_mesh(file, make_text_info(file, face, "H", style, 0.)).bounding_box().size().y();
}

double size_for_cap_height(const FontFilePtr& file, const std::string& face, const TextStyle& style, double cap_mm) {
    return largest_size(
        [&](double size) {
            TextStyle s = style;
            s.size_mm   = size;
            return cap_height_mm(file, face, s) <= cap_mm;
        },
        "the capital height");
}

double size_for_box(const FontFilePtr& file, const std::string& face, const std::string& text,
                    const TextStyle& style, double w_mm, double h_mm) {
    return largest_size(
        [&](double size) {
            TextStyle s = style;
            s.size_mm   = size;
            const Vec3d box = build_text_mesh(file, make_text_info(file, face, text, s, 0.)).bounding_box().size();
            return box.x() <= w_mm && box.y() <= h_mm;
        },
        "the text into the box");
}

Transformation text_instance_transformation(const Vec3d& at, double rotate_deg, bool mirror) {
    return Transformation(Slic3r::Geometry::translation_transform(at) *
                          Slic3r::Geometry::rotation_transform(Vec3d(0., 0., Slic3r::Geometry::deg2rad(rotate_deg))) *
                          Slic3r::Geometry::scale_transform(Vec3d(mirror ? -TEXT_MIRROR_SCALE : 1., 1., 1.)));
}

// GenerateTextJob::get_sub_mesh_tran, EmbossJob.cpp, for embedded depth 0.
Transformation text_letter_transformation(const Vec3d& position, const Vec3d& normal, const Vec3d& up) {
    double           angle;
    Vec3d            axis;
    Slic3r::Matrix3d turn;
    Slic3r::Geometry::rotation_from_two_vectors(Vec3d::UnitZ(), normal, axis, angle, &turn);
    Transform3d face_normal = Transform3d::Identity();
    face_normal.rotate(Eigen::AngleAxisd(angle, axis.normalized()));

    const Vec3d now    = turn * Vec3d::UnitY();
    const Vec3d wanted = (up - normal.dot(up) * normal).normalized();
    Slic3r::Geometry::rotation_from_two_vectors(now, wanted, axis, angle, &turn);
    if (std::abs(angle - PI) < EPSILON) axis = normal;
    Transform3d face_up = Transform3d::Identity();
    face_up.rotate(Eigen::AngleAxisd(angle, axis.normalized()));

    Transformation out(Transform3d(face_up * face_normal));
    out.set_offset(position);
    return out;
}

} // namespace bambu_cli
