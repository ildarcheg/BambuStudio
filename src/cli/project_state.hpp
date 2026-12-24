#pragma once

#include "libslic3r/Model.hpp"
#include "libslic3r/PrintConfig.hpp"
#include "libslic3r/Format/bbs_3mf.hpp"

#include "layer_taper.hpp"

#include <array>
#include <cstddef>
#include <map>
#include <string>
#include <vector>

namespace bambu_cli {

// A pause or custom G-code item added by a `project apply` plate.add-pause
// or plate.add-gcode step, kept for the post-loop re-check
// (recheck_added_pauses, project_apply_internal.hpp). <type> is the item's
// type (PausePrint or Custom); the re-check and the remove ops match on it.
// <plate> identifies the plate by pointer, so later plate removals and
// re-indexing don't confuse it; remove_plate erases a plate's entries
// before deleting it, so the pointer never dangles or aliases a new plate.
// <z> is the stored print_z. <step_index> is the 1-based manifest step,
// stamped by run_apply after the handler returns (0 until then).
// <added_in_grid> is true when the add ran in grid mode (--layer or --z):
// the re-check then refuses a plate that has left grid mode since.
struct AddedPause {
    Slic3r::PlateData* plate         = nullptr;
    double             z             = 0.0;
    int                step_index    = 0;
    bool               added_in_grid = false;
    Slic3r::CustomGCode::Type type   = Slic3r::CustomGCode::PausePrint;
};

// What a plate's pictures show: its parts, their poses and their colours.
// Recorded when the pictures are read or set and compared before a save
// (plate_pictures.hpp), so that pictures of something else are not kept.
struct PlateView {
    struct Part {
        std::size_t            volume_id = 0;   // ObjectID, never reused
        std::string            colour;
        std::array<double, 16> pose{};          // world matrix
    };
    std::vector<Part> parts;
};

// Single-flow state container: every command does
//   load_project(in.3mf) -> mutation -> save_project(out.3mf) -> guard -> rename.
struct ProjectState {
    Slic3r::Model                 model;
    Slic3r::DynamicPrintConfig    project_config;
    Slic3r::PlateDataPtrs         plate_data;   // raw pointers; owned (released in dtor)
    std::vector<AddedPause>       added_pauses; // project apply only; see AddedPause
    std::vector<SetTaper>         set_tapers;   // the slopes this run set, one per object; see SetTaper
    std::vector<std::string>      notes;        // things the user should know; shown with the result
    // Per plate, what its current pictures show. No entry: a plate added by
    // this process. remove_plate erases a plate's entry before freeing it,
    // so a key never aliases a new plate.
    std::map<const Slic3r::PlateData*, PlateView> picture_views;

    ProjectState() = default;
    ~ProjectState();

    ProjectState(const ProjectState&) = delete;
    ProjectState& operator=(const ProjectState&) = delete;
    // Move-construction is safe (vector move leaves the source empty, so
    // the source dtor deletes nothing). Move-ASSIGN is deleted: the
    // defaulted one would replace the target's plate_data pointers without
    // deleting them — a silent leak. Nothing move-assigns a ProjectState;
    // keep it that way.
    ProjectState(ProjectState&&) = default;
    ProjectState& operator=(ProjectState&&) = delete;
};

} // namespace bambu_cli
