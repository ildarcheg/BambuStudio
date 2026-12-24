// What Bambu Studio's Text tool does to the position of a text we made.
//
// The tool splits the object's matrix into rotation, scale and mirror with
// Geometry::Transformation, which leaves the choice of the mirrored axis to
// rounding noise when the matrix is an exact mirror. Depending on the angle,
// the text then changes its size when it is opened, or loses its mirror when
// it is turned. text_instance_transformation avoids that by scaling the
// mirrored axis by TEXT_MIRROR_SCALE. (Confirmed in Bambu Studio 2.9.2.65 on
// 2026-12-23; spec 2026-12-23-add-text-object-design.md, "The mirror trap".)
//
// This replays the tool's matrix handling (GLGizmoText.cpp, v02.09.02.62) at
// every angle. If a port changes the decomposition or the tool, compare the
// functions named below again before touching the constant.
#include <catch2/catch.hpp>

#include "text_layout.hpp"

#include "libslic3r/Emboss.hpp"
#include "libslic3r/Geometry.hpp"

#include <cmath>
#include <cstdlib>
#include <iomanip>
#include <sstream>

using namespace Slic3r;
using Geometry::Transformation;

namespace {

constexpr double UP_LIMIT  = 0.9;     // SurfaceDrag.hpp
constexpr double TOOL_NEAR = 1e-4;    // is_approx's EPSILON

// The matrix as _add_build_to_archive writes it: 9 significant digits.
Transformation as_stored(const Transformation& t) {
    Transform3d m = t.get_matrix();
    for (int row = 0; row < 3; ++row)
        for (int col = 0; col < 4; ++col) {
            std::ostringstream os;
            os << std::setprecision(9) << m(row, col);
            m(row, col) = std::atof(os.str().c_str());
        }
    return Transformation(m);
}

struct Tool {
    Transformation instance, part, world;
    Vec3d          position, normal, up;
    double         angle_deg = 0., size = 0.;
    bool           absorbed = false;

    // absorb_text_scale_into_parameters
    bool absorb() {
        const Vec3d s = Transformation(instance.get_matrix() * part.get_matrix()).get_scaling_factor();
        if (std::abs(s.y() - 1.) < TOOL_NEAR && std::abs(s.z() - 1.) < TOOL_NEAR) return false;
        size *= s.y();
        return true;
    }
    void read_axes() { up = world.get_matrix().linear().col(1); normal = world.get_matrix().linear().col(2); }

    // load_init_text
    Tool(const Transformation& object, double angle, double font_size)
        : instance(object), angle_deg(angle), size(font_size) {
        world.set_matrix(instance.get_matrix() * part.get_matrix());
        position = world.get_offset();
        read_axes();
        absorbed = absorb();
    }
    // generate_text_tran_in_world
    void place_world() {
        const Vec3d z = normal.normalized(), y = Emboss::suggest_up(z, UP_LIMIT), x = y.cross(z);
        Transformation turn;
        turn.set_rotation(Vec3d(0., 0., Geometry::deg2rad(angle_deg)));
        world.set_matrix(Geometry::generate_transform(x, y, z, position).get_matrix() * turn.get_matrix());
    }
    // normalize_absorbed_text_scale, called when the mesh is rebuilt
    void retype() {
        if (!absorbed) return;
        const Vec3d s = world.get_scaling_factor(), m = world.get_mirror();
        world.set_scaling_factor(Vec3d(s.x() / s.y(), 1., 1.));
        world.set_mirror(m);
        part.set_matrix(instance.get_matrix().inverse() * world.get_matrix());
        read_axes();
        absorbed = false;
    }
    // update_text_tran_in_model_object(false) after the object was dragged
    void drag() { place_world(); read_axes(); }
    // update_text_tran_in_model_object(true): the angle was changed, or undo / redo
    void turn_or_undo() {
        const Transformation now(instance.get_matrix() * part.get_matrix());
        const Vec3d          s = now.get_scaling_factor(), m = now.get_mirror();
        if (!absorbed) absorb();
        absorbed = false;
        place_world();
        world.set_scaling_factor(Vec3d(s.x() / s.y(), 1., 1.));
        world.set_mirror(m);
        read_axes();
        part.set_matrix(instance.get_matrix().inverse() * world.get_matrix());
    }
    // GenerateTextJob: rebuild every letter upright about its place on the
    // line. Returns how far a corner of a letter lands from where it was.
    double moved(const Transform3d& before) const {
        const Transform3d inv =
            Transform3d((instance.get_matrix_no_offset() * part.get_matrix_no_offset()).inverse());
        const Vec3d local_normal = (inv.linear() * normal).normalized(), local_up = inv.linear() * up;
        double      worst        = 0.;
        for (double place : {-30., 0., 30.}) {
            const Transform3d letter =
                bambu_cli::text_letter_transformation(Vec3d(place, 0., 0.), local_normal, local_up).get_matrix();
            for (double x : {-3., 3.})
                for (double y : {-4., 4.})
                    for (double z : {0., 0.8}) {
                        const Vec3d corner(x, y, z);
                        const Vec3d after = instance.get_matrix() * (part.get_matrix() * (letter * corner));
                        worst = std::max(worst, (after - before * (Vec3d(place, 0., 0.) + corner)).norm());
                    }
        }
        return worst;
    }
};

struct Outcome { int angles = 0, resized = 0, moved = 0; };

template <typename MakeInstance> Outcome sweep(MakeInstance make) {
    Outcome out;
    for (int tenth = -1800; tenth <= 1800; ++tenth) {
        const double         angle  = tenth / 10.;
        const Transformation object = as_stored(make(angle));
        ++out.angles;
        if (std::abs(Tool(object, angle, 10.).size - 10.) > 1e-3) ++out.resized;
        Tool typed(object, angle, 10.), dragged(object, angle, 10.), turned(object, angle, 10.);
        typed.retype();
        dragged.drag();
        dragged.retype();
        turned.turn_or_undo();
        turned.retype();
        for (const Tool* t : {&typed, &dragged, &turned})
            if (t->moved(object.get_matrix()) > 0.02) { ++out.moved; break; }
    }
    return out;
}

const Vec3d AT(128., 128., 0.015);

} // namespace

TEST_CASE("text edit replay: a mirrored text survives the Text tool at every angle", "[unit][text_replay]") {
    const Outcome o = sweep([](double a) { return bambu_cli::text_instance_transformation(AT, a, true); });
    CHECK(o.angles == 3601);
    CHECK(o.resized == 0);
    CHECK(o.moved == 0);
}

TEST_CASE("text edit replay: an unmirrored text survives too", "[unit][text_replay]") {
    const Outcome o = sweep([](double a) { return bambu_cli::text_instance_transformation(AT, a, false); });
    CHECK(o.resized == 0);
    CHECK(o.moved == 0);
}

// The reason for TEXT_MIRROR_SCALE. If this starts failing, upstream may have
// fixed the decomposition and the constant could go.
TEST_CASE("text edit replay: an exact mirror does not survive", "[unit][text_replay]") {
    const Outcome o = sweep([](double a) {
        return Transformation(Geometry::translation_transform(AT) *
                              Geometry::rotation_transform(Vec3d(0., 0., Geometry::deg2rad(a))) *
                              Geometry::scale_transform(Vec3d(-1., 1., 1.)));
    });
    CHECK(o.resized > 100);
    CHECK(o.moved > 100);
}

TEST_CASE("text_instance_transformation: turned after mirrored, almost exactly", "[unit][text_replay]") {
    const Transform3d m = bambu_cli::text_instance_transformation(Vec3d(10., 20., 3.), 90., true).get_matrix();
    // Along the reading direction: mirrored to -x, then turned to -y.
    const Vec3d p = m * Vec3d(50., 0., 0.);
    CHECK(p.x() == Approx(10.).margin(1e-9));
    CHECK(p.y() == Approx(-30.).margin(1e-3));
    CHECK(p.z() == Approx(3.));
    // Up: turned to -x, not mirrored.
    CHECK((m * Vec3d(0., 5., 0.)).x() == Approx(5.).margin(1e-9));
    CHECK(m.linear().determinant() < 0.);
}
