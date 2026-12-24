#pragma once

// Internal API for project_apply, exposed to unit tests. Not part of the
// public CLI surface.

#include "../exception_dispatch.hpp"   // MutationExceptionMap
#include "../exceptions.hpp"           // InvalidStateError

#include <nlohmann/json.hpp>
#include <string>
#include <functional>
#include <unordered_map>

namespace bambu_cli {

// Maximum number of operations allowed in a single manifest.
inline constexpr std::size_t MAX_MANIFEST_OPS = 10000;

// Validate the top-level shape of a parsed manifest JSON value:
//   - must be an object
//   - version key present and integer == 1
//   - operations key present and array
//   - no unknown top-level keys
//   - operations.size() <= MAX_MANIFEST_OPS
//   - every step is an object with a non-empty string "op" key
//
// Throws ManifestFieldError on any failure. Does NOT validate per-op
// field shapes (that's the per-handler responsibility during dispatch).
void parse_and_validate_manifest(const nlohmann::json& m);

// One handler per op. Receives the full step object (including its `op`
// field, which handlers ignore via require_only). Throws on any error.
struct ProjectState;
using OpHandler = std::function<void(ProjectState&, const nlohmann::json&)>;

struct HandlerEntry {
    OpHandler            fn;
    MutationExceptionMap overrides;   // empty for ops without exit-7 remapping
};

class HandlerRegistry {
public:
    HandlerRegistry();
    const HandlerEntry& lookup(const std::string& op) const;
private:
    std::unordered_map<std::string, HandlerEntry> m_handlers;
};

// The ops that record ProjectState::added_pauses.
inline constexpr const char* ADD_PAUSE_OP = "plate.add-pause";
inline constexpr const char* ADD_GCODE_OP = "plate.add-gcode";

// An item added by an earlier plate.add-pause or plate.add-gcode step no
// longer passes its z-based checks after the whole manifest ran. An
// InvalidStateError (exit 7: the step's arguments were valid; later steps
// changed the state) that carries the add step's 1-based index and op, so
// run_apply reports it as a failure of that step.
class AddedPauseRecheckError : public InvalidStateError {
public:
    AddedPauseRecheckError(const std::string& what, int step_index,
                           const char* op = ADD_PAUSE_OP)
        : InvalidStateError(what), m_step_index(step_index), m_op(op) {}
    int         step_index() const noexcept { return m_step_index; }
    const char* op() const noexcept { return m_op; }
private:
    int         m_step_index;
    const char* m_op;
};

// Post-loop re-check of the pauses and custom G-code items this manifest
// added (ProjectState::added_pauses; plan 2026-12-11 section 6, plan
// 2026-12-16 section 6). Runs after the op loop and before save, on
// --dry-run too. Each entry is dropped when its plate is gone, or when no
// item of its type within 1e-6 of its z remains on that plate (a later
// remove op took it). Every other entry is refused when it was added in
// grid mode and the plate has left grid mode since (plate_grid_blocker),
// and otherwise goes through check_layer_item_z at the plate's current
// index. The first failure throws AddedPauseRecheckError naming the op that
// added the entry. Items that were in the input project are never
// re-checked. Entries are checked in step order.
void recheck_added_pauses(ProjectState& state);

// A slope set by an earlier step no longer fits after the whole manifest ran.
// Reported as a failure of the step that set it, as AddedPauseRecheckError is.
class TaperRecheckError : public InvalidStateError {
public:
    TaperRecheckError(const std::string& what, int step_index, std::string op)
        : InvalidStateError(what), m_step_index(step_index), m_op(std::move(op)) {}
    int                step_index() const noexcept { return m_step_index; }
    const std::string& op() const noexcept { return m_op; }
private:
    int         m_step_index;
    std::string m_op;
};

// Post-loop re-check of the slopes this manifest set (ProjectState::set_tapers),
// after recheck_added_pauses. An entry whose object or heights are gone is
// dropped. The first one, in step order, whose object, layer height, first
// layer height or limits changed since throws TaperRecheckError. The others get
// the report the final project gives. Layer heights
// that were in the input project only give a note (layer_height_notes).
void recheck_tapers(ProjectState& state);

} // namespace bambu_cli
