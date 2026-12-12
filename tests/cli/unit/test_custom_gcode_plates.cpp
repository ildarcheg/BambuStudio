// Per-plate custom G-code map (Model::plates_custom_gcodes) maintenance:
//  - remove_plate / add_plate keep the 0-based map keys aligned with the
//    re-compacted plate positions (bug 2b, plan 2026-12-11 section 2);
//  - config set/unset refuse to drop or empty the project key the
//    exporter dereferences for PausePrint / Template items (bug 2a).
// Items are injected straight into the map; no binary fixture.
#include <catch2/catch.hpp>
#include "unit_helpers.hpp"
#include "project_ops.hpp"
#include "exceptions.hpp"

#include <libslic3r/CustomGCode.hpp>

#include <stdexcept>
#include <vector>

using bambu_cli::ProjectState;
namespace CG = Slic3r::CustomGCode;

namespace {

CG::Item pause_at(double z) { return {z, CG::PausePrint, 1, "", ""}; }
CG::Item template_at(double z) { return {z, CG::Template, 1, "", ""}; }

void put(ProjectState& s, int key, const CG::Item& item) {
    auto& info = s.model.plates_custom_gcodes[key];
    info.mode = CG::SingleExtruder;
    info.gcodes.push_back(item);
}

std::vector<int> keys_of(const ProjectState& s) {
    std::vector<int> out;
    for (const auto& kv : s.model.plates_custom_gcodes) out.push_back(kv.first);
    return out;
}

double only_z(const ProjectState& s, int key) {
    auto it = s.model.plates_custom_gcodes.find(key);
    REQUIRE(it != s.model.plates_custom_gcodes.end());
    REQUIRE(it->second.gcodes.size() == 1);
    return it->second.gcodes.front().print_z;
}

} // namespace

// ---------------------------------------------------------------------------
// remove_plate / add_plate re-keying
// ---------------------------------------------------------------------------

TEST_CASE("remove_plate: middle plate removed -> later plate's pauses shift "
          "down one key", "[unit][plates][custom_gcode]") {
    ProjectState s;
    bambu_cli_unit::make_minimal_state(s, 3);   // Plate-1, Plate-2, Plate-3
    put(s, 0, pause_at(1.0));
    put(s, 2, pause_at(3.0));

    REQUIRE(bambu_cli::remove_plate(s, "Plate-2").ok);

    REQUIRE(keys_of(s) == std::vector<int>{0, 1});
    REQUIRE(only_z(s, 0) == Approx(1.0));
    REQUIRE(only_z(s, 1) == Approx(3.0));   // Plate-3, now at index 1
}

TEST_CASE("remove_plate: the removed plate's own pauses are erased and "
          "higher keys shift", "[unit][plates][custom_gcode]") {
    ProjectState s;
    bambu_cli_unit::make_minimal_state(s, 3);
    put(s, 0, pause_at(1.0));
    put(s, 1, pause_at(2.0));
    put(s, 2, pause_at(3.0));

    REQUIRE(bambu_cli::remove_plate(s, "Plate-1").ok);

    REQUIRE(keys_of(s) == std::vector<int>{0, 1});
    REQUIRE(only_z(s, 0) == Approx(2.0));   // was Plate-2
    REQUIRE(only_z(s, 1) == Approx(3.0));   // was Plate-3
}

TEST_CASE("remove_plate: orphan keys at or beyond the new plate count are "
          "dropped", "[unit][plates][custom_gcode]") {
    ProjectState s;
    bambu_cli_unit::make_minimal_state(s, 3);
    put(s, 0, pause_at(1.0));
    put(s, 5, pause_at(5.0));   // orphan: no plate 6 exists

    REQUIRE(bambu_cli::remove_plate(s, "Plate-3").ok);

    REQUIRE(keys_of(s) == std::vector<int>{0});
    REQUIRE(only_z(s, 0) == Approx(1.0));
}

TEST_CASE("remove_plate: unknown plate leaves the map untouched",
          "[unit][plates][custom_gcode]") {
    ProjectState s;
    bambu_cli_unit::make_minimal_state(s, 2);
    put(s, 0, pause_at(1.0));
    put(s, 1, pause_at(2.0));
    put(s, 4, pause_at(4.0));   // orphan stays: nothing was removed

    REQUIRE_THROWS_AS(bambu_cli::remove_plate(s, "Missing"), std::out_of_range);
    REQUIRE(keys_of(s) == std::vector<int>{0, 1, 4});
}

TEST_CASE("add_plate: an orphan map key at the new plate's index is erased",
          "[unit][plates][custom_gcode]") {
    ProjectState s;
    bambu_cli_unit::make_minimal_state(s, 1);
    put(s, 0, pause_at(1.0));
    put(s, 1, pause_at(2.0));   // orphan at the index the new plate takes
    put(s, 3, pause_at(3.0));   // not the new index: left alone here

    REQUIRE(bambu_cli::add_plate(s, "Plate-2").ok);

    REQUIRE(keys_of(s) == std::vector<int>{0, 3});
    REQUIRE(only_z(s, 0) == Approx(1.0));
}

// ---------------------------------------------------------------------------
// config set / unset refusals
// ---------------------------------------------------------------------------

TEST_CASE("config_unset: machine_pause_gcode refused while a pause exists",
          "[unit][config][custom_gcode]") {
    ProjectState s;
    bambu_cli_unit::load_reference_into(s);
    REQUIRE(s.project_config.has("machine_pause_gcode"));
    put(s, 0, pause_at(2.0));

    REQUIRE_THROWS_AS(bambu_cli::config_unset(s, "", "machine_pause_gcode"),
                      bambu_cli::InvalidStateError);
    REQUIRE(s.project_config.has("machine_pause_gcode"));
}

TEST_CASE("config_unset: template_custom_gcode refused while a template item "
          "exists", "[unit][config][custom_gcode]") {
    ProjectState s;
    bambu_cli_unit::load_reference_into(s);
    REQUIRE(s.project_config.has("template_custom_gcode"));
    put(s, 0, template_at(2.0));

    REQUIRE_THROWS_AS(bambu_cli::config_unset(s, "", "template_custom_gcode"),
                      bambu_cli::InvalidStateError);
    REQUIRE(s.project_config.has("template_custom_gcode"));
}

TEST_CASE("config_unset: pause/template keys are unsettable when no item "
          "needs them", "[unit][config][custom_gcode]") {
    ProjectState s;
    bambu_cli_unit::load_reference_into(s);
    // A Template item does not pin machine_pause_gcode, and a PausePrint
    // item does not pin template_custom_gcode.
    SECTION("template item only -> machine_pause_gcode may go") {
        put(s, 0, template_at(2.0));
        REQUIRE(bambu_cli::config_unset(s, "", "machine_pause_gcode").ok);
        REQUIRE_FALSE(s.project_config.has("machine_pause_gcode"));
    }
    SECTION("pause item only -> template_custom_gcode may go") {
        put(s, 0, pause_at(2.0));
        REQUIRE(bambu_cli::config_unset(s, "", "template_custom_gcode").ok);
        REQUIRE_FALSE(s.project_config.has("template_custom_gcode"));
    }
    SECTION("no items -> machine_pause_gcode may go") {
        REQUIRE(bambu_cli::config_unset(s, "", "machine_pause_gcode").ok);
        REQUIRE_FALSE(s.project_config.has("machine_pause_gcode"));
    }
}

TEST_CASE("config_set: empty machine_pause_gcode refused while a pause exists",
          "[unit][config][custom_gcode]") {
    ProjectState s;
    bambu_cli_unit::load_reference_into(s);
    const std::string before = s.project_config.opt_string("machine_pause_gcode");
    REQUIRE_FALSE(before.empty());
    put(s, 1, pause_at(2.0));   // any key counts, even an orphan

    REQUIRE_THROWS_AS(bambu_cli::config_set(s, "", "machine_pause_gcode", ""),
                      bambu_cli::InvalidStateError);
    REQUIRE(s.project_config.opt_string("machine_pause_gcode") == before);

    // A non-empty value is still accepted.
    REQUIRE(bambu_cli::config_set(s, "", "machine_pause_gcode", "M601").ok);
    REQUIRE(s.project_config.opt_string("machine_pause_gcode") == "M601");
}

TEST_CASE("config_set: empty machine_pause_gcode allowed without pauses",
          "[unit][config][custom_gcode]") {
    ProjectState s;
    bambu_cli_unit::load_reference_into(s);
    put(s, 0, template_at(2.0));   // a template item does not pin it
    REQUIRE(bambu_cli::config_set(s, "", "machine_pause_gcode", "").ok);
    REQUIRE(s.project_config.opt_string("machine_pause_gcode").empty());
}

// ---------------------------------------------------------------------------
// Refusal messages: where the item is, and how to fix it
// ---------------------------------------------------------------------------

TEST_CASE("config set/unset refusals name the plate and the next step",
          "[unit][config][custom_gcode]") {
    ProjectState s;
    bambu_cli_unit::load_reference_into(s);
    const std::string name = s.plate_data.at(0)->plate_name;
    REQUIRE_FALSE(name.empty());

    SECTION("pause on a plate") {
        put(s, 0, pause_at(2.0));
        REQUIRE_THROWS_WITH(
            bambu_cli::config_unset(s, "", "machine_pause_gcode"),
            Catch::Contains("plate 1 ('" + name + "') has pause items") &&
            Catch::Contains("`plate remove-pause <in.3mf> --plate \"" + name + "\" --all`"));
        REQUIRE_THROWS_WITH(
            bambu_cli::config_set(s, "", "machine_pause_gcode", ""),
            Catch::Contains("to empty: plate 1 ('" + name + "') has pause items") &&
            Catch::Contains("plate remove-pause"));
    }
    SECTION("template on a plate") {
        put(s, 0, template_at(2.0));
        REQUIRE_THROWS_WITH(
            bambu_cli::config_unset(s, "", "template_custom_gcode"),
            Catch::Contains("plate 1 ('" + name + "') has template items") &&
            Catch::Contains("remove the template items in Bambu Studio"));
    }
    SECTION("orphan map key is not reported as a plate") {
        put(s, 3, pause_at(2.0));
        REQUIRE_THROWS_WITH(
            bambu_cli::config_unset(s, "", "machine_pause_gcode"),
            Catch::Contains("custom G-code map key 3 (no such plate) has pause items") &&
            !Catch::Contains("plate 4") &&
            Catch::Contains("adding and removing a scratch plate in one `project apply") &&
            Catch::Contains("\"op\": \"plate.add\"") &&
            Catch::Contains("\"op\": \"plate.remove\""));
    }
}
