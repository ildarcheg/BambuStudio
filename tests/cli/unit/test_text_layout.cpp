// The letters of a text object (src/cli/text_layout.hpp): the same mesh as
// Bambu Studio's Text tool makes, and the size searches built on it.
#include <catch2/catch.hpp>

#include "io.hpp"
#include "project_state.hpp"
#include "text_font.hpp"
#include "text_layout.hpp"

#include "libslic3r/Model.hpp"
#include "libslic3r/TriangleMesh.hpp"

#include <boost/filesystem.hpp>

#include <algorithm>
#include <cmath>
#include <stdexcept>
#include <string>

using namespace bambu_cli;
namespace fs = boost::filesystem;

namespace {

const LoadedFont& sans() {
    static const LoadedFont font =
        load_font_file(std::string(BAMBU_CLI_FONT_DIR) + "/HarmonyOS_Sans_SC_Regular.ttf");
    return font;
}

Slic3r::TriangleMesh letters(const std::string& text, const TextStyle& style) {
    return build_text_mesh(sans().file, make_text_info(sans().file, sans().face, text, style, 0.));
}
Slic3r::BoundingBoxf3 box(const std::string& text, const TextStyle& style) {
    return letters(text, style).bounding_box();
}

double font_units_to_mm(int units, double size) {
    return units * size / sans().file->infos.front().unit_per_em;
}

// Largest distance from a vertex of <a> to the nearest vertex of <b>.
double farthest(const Slic3r::TriangleMesh& a, const Slic3r::TriangleMesh& b) {
    double worst = 0.;
    for (const auto& p : a.its.vertices) {
        float best = std::numeric_limits<float>::max();
        for (const auto& q : b.its.vertices) best = std::min(best, (p - q).squaredNorm());
        worst = std::max(worst, std::sqrt(static_cast<double>(best)));
    }
    return worst;
}

bool is_hundredths(double v) { return std::abs(v * 100. - std::round(v * 100.)) < 1e-6; }

} // namespace

// Every project in fixtures/text was saved by Bambu Studio after its own Text
// tool made the letters. A file added there is checked without a code change.
TEST_CASE("text layout: same settings and letters as Bambu Studio's Text tool", "[unit][text_layout]") {
#ifndef _WIN32
    WARN("the fixtures use Segoe Script, which only Windows has; skipped");
    SUCCEED();
#else
    int texts = 0;
    for (fs::directory_iterator it(BAMBU_CLI_TEXT_FIXTURE_DIR), end; it != end; ++it) {
        if (it->path().extension() != ".3mf") continue;
        ProjectState state;
        REQUIRE(load_project(it->path().string(), state).ok);
        for (const auto* object : state.model.objects)
            for (const auto* part : object->volumes) {
                if (!part->is_text()) continue;
                ++texts;
                INFO(it->path().filename().string());
                const Slic3r::TextInfo& want = part->get_text_info();
                const auto&             prop = want.text_configuration.style.prop;
                const LoadedFont        font = load_installed_font(want.m_font_name);

                TextStyle style;
                style.size_mm      = want.m_font_size;
                style.thickness_mm = want.m_thickness;
                style.char_gap_mm  = want.m_text_gap;
                style.line_gap_mm  = prop.line_gap.value_or(0) * double(want.m_font_size) /
                                     font.file->infos.front().unit_per_em;
                style.bold         = want.m_bold;
                style.italic       = want.m_italic;
                style.halign       = static_cast<TextHAlign>(prop.align.first);
                style.valign       = static_cast<TextVAlign>(prop.align.second);
                const Slic3r::TextInfo got =
                    make_text_info(font.file, font.face, want.m_text, style, want.m_rotate_angle);

                CHECK(got.m_text == want.m_text);
                CHECK(got.m_font_name == want.m_font_name);
                CHECK(got.m_font_version == want.m_font_version);
                CHECK(got.text_configuration.style.name == want.text_configuration.style.name);
                CHECK(got.m_curr_font_idx == want.m_curr_font_idx);
                CHECK(got.m_font_size == Approx(want.m_font_size));
                CHECK(got.m_thickness == Approx(want.m_thickness));
                CHECK(got.m_embeded_depth == want.m_embeded_depth);
                CHECK(got.m_rotate_angle == Approx(want.m_rotate_angle));
                CHECK(got.m_text_gap == Approx(want.m_text_gap));
                CHECK(got.m_bold == want.m_bold);
                CHECK(got.m_italic == want.m_italic);
                CHECK(got.m_surface_type == want.m_surface_type);
                CHECK(got.m_rr.mesh_id == want.m_rr.mesh_id);
                const auto& got_prop = got.text_configuration.style.prop;
                CHECK(got_prop.boldness.value_or(0.f) == Approx(prop.boldness.value_or(0.f)));
                CHECK(got_prop.skew.value_or(0.f) == Approx(prop.skew.value_or(0.f)));
                CHECK(got_prop.line_gap.value_or(0) == prop.line_gap.value_or(0));
                CHECK(got_prop.align == prop.align);

                const Slic3r::TriangleMesh ours = build_text_mesh(font.file, got);
                CHECK(ours.its.vertices.size() == part->mesh().its.vertices.size());
                CHECK(ours.its.indices.size() == part->mesh().its.indices.size());
                CHECK(farthest(ours, part->mesh()) < 0.02);
                CHECK(farthest(part->mesh(), ours) < 0.02);
            }
    }
    REQUIRE(texts >= 1);
#endif
}

TEST_CASE("text layout: a closed mesh as thick as asked", "[unit][text_layout]") {
    TextStyle style;
    style.thickness_mm = 0.8;
    const auto mesh = letters("John & Mary", style);
    CHECK(mesh.stats().open_edges == 0);
    CHECK(mesh.bounding_box().min.z() == Approx(-0.015).margin(1e-5));   // as the tool: 0.015 below its origin
    CHECK(mesh.bounding_box().size().z() == Approx(0.8).margin(1e-5));
}

TEST_CASE("text layout: the second line sits one line height lower", "[unit][text_layout]") {
    const TextStyle style;   // size 10
    const auto&     info = sans().file->infos.front();
    const double    line = font_units_to_mm(info.ascent - info.descent + info.linegap, 10.);
    CHECK(box("H\nH", style).size().y() - box("H", style).size().y() == Approx(line).margin(0.02));
    CHECK(box("H\nH", style).size().x() == Approx(box("H", style).size().x()).margin(1e-3));
}

TEST_CASE("text layout: the anchor follows the alignment", "[unit][text_layout]") {
    TextStyle style;   // size 10, centre, middle
    CHECK(std::abs(box("HHH", style).center().x()) < 0.2);
    CHECK(box("HHH", style).min.y() < -1.);
    CHECK(box("HHH", style).max.y() > 1.);

    style.halign = TextHAlign::Left;
    CHECK(box("HHH", style).min.x() >= 0.);
    CHECK(box("HHH", style).min.x() < 2.);
    style.halign = TextHAlign::Right;
    CHECK(box("HHH", style).max.x() <= 0.);
    CHECK(box("HHH", style).max.x() > -2.);

    style.valign = TextVAlign::Top;
    CHECK(box("HHH", style).max.y() <= 0.);
    style.valign = TextVAlign::Bottom;
    CHECK(box("HHH", style).min.y() == Approx(0.).margin(0.01));
}

TEST_CASE("text layout: gaps are in millimetres", "[unit][text_layout]") {
    TextStyle plain, spaced;
    spaced.char_gap_mm = 1.;
    CHECK(box("HHHHH", spaced).size().x() - box("HHHHH", plain).size().x() == Approx(4.).margin(0.02));
    TextStyle apart;
    apart.line_gap_mm = 3.;
    CHECK(box("H\nH", apart).size().y() - box("H\nH", plain).size().y() == Approx(3.).margin(0.02));
}

TEST_CASE("text layout: bold and italic are the tool's B and I buttons", "[unit][text_layout]") {
    TextStyle bold, italic;
    bold.bold     = true;
    italic.italic = true;
    const auto b = make_text_info(sans().file, sans().face, "H", bold, 0.);
    CHECK(b.m_bold);
    CHECK(b.text_configuration.style.prop.boldness.value_or(0.f) ==
          Approx(sans().file->infos.front().ascent / 4.f));
    CHECK(box("H", bold).size().x() > box("H", TextStyle()).size().x() + 0.1);
    const auto i = make_text_info(sans().file, sans().face, "H", italic, 0.);
    CHECK(i.m_italic);
    CHECK(i.text_configuration.style.prop.skew.value_or(0.f) == Approx(0.2f));
    CHECK(box("H", italic).size().x() > box("H", TextStyle()).size().x() + 0.1);
}

TEST_CASE("size_for_cap_height: the largest size in 0.01 mm steps that keeps to it", "[unit][text_layout]") {
    TextStyle    style;
    const double size = size_for_cap_height(sans().file, sans().face, style, 9.);
    CHECK(is_hundredths(size));
    style.size_mm = size;
    CHECK(cap_height_mm(sans().file, sans().face, style) <= 9.);
    CHECK(cap_height_mm(sans().file, sans().face, style) == Approx(9.).margin(0.02));
    style.size_mm = size + 0.01;
    CHECK(cap_height_mm(sans().file, sans().face, style) > 9.);
}

TEST_CASE("size_for_box: the largest size in 0.01 mm steps whose letters fit", "[unit][text_layout]") {
    for (const std::string text : {"John & Mary", "John &\nMary"}) {
        INFO(text);
        TextStyle style;
        style.char_gap_mm = 0.5;   // doesn't scale with the size
        const double size = size_for_box(sans().file, sans().face, text, style, 60., 20.);
        CHECK(is_hundredths(size));
        const auto fits = [&](double s) {
            style.size_mm = s;
            const auto b  = box(text, style).size();
            return b.x() <= 60. && b.y() <= 20.;
        };
        CHECK(fits(size));
        CHECK_FALSE(fits(size + 0.01));
    }
}

TEST_CASE("size searches: refuse a limit no size can meet", "[unit][text_layout]") {
    REQUIRE_THROWS_AS(size_for_box(sans().file, sans().face, "John", TextStyle(), 0.1, 0.1), std::invalid_argument);
    REQUIRE_THROWS_AS(size_for_cap_height(sans().file, sans().face, TextStyle(), 0.1), std::invalid_argument);
}

TEST_CASE("text options: line ends and escapes", "[unit][text_layout]") {
    CHECK(normalize_text("a\r\nb\rc\nd") == "a\nb\nc\nd");
    CHECK(unescape_text_option("a\\nb") == "a\nb");
    CHECK(unescape_text_option("a\\\\nb") == "a\\nb");   // \\n: a backslash, then an n
    CHECK(unescape_text_option("a\\xb\\") == "a\\xb\\");
}
