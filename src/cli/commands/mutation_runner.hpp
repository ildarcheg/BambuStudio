#pragma once

// run_mutation: the load-mutate-save envelope used by every mutating CLI
// subcommand. Sibling pattern: matches OrcaSlicer's
// `orca_cli::commands::run_mutation` template
// (src/cli/commands/mutation_runner.hpp).
//
// The envelope owns the boilerplate that was previously inlined into each
// callback (and partially folded into the transitional run_op_or_exit
// from Phase A.3):
//
//   1. load_project(in_path) into a fresh ProjectState. On failure, emit
//      Shape A error and std::exit with the IoResult's exit_code.
//   2. Invoke the mutator. The mutator returns the success message string
//      that emit_ok will print. The mutator may throw a typed/stdlib
//      exception on error.
//   3. save_project(state, out_path). On failure, emit + exit.
//   4. emit_ok(mode, "ok", success_msg), with state.notes and a note for
//      every object whose variable layer heights no longer fit.
//
// With save = false (a verb's --dry-run) step 3 is skipped.
//
// On any thrown exception from the mutator:
//   - first consults the MutationExceptionMap override (keyed on dynamic
//     std::type_index) and, if found, emits with the overridden
//     (exit_code, error_code) and std::exit-s;
//   - otherwise applies the built-in typed-exception defaults documented
//     against each catch clause below.
//
// No callback that uses run_mutation needs to call std::exit directly.

#include "../exception_dispatch.hpp"
#include "../exceptions.hpp"
#include "../exit_codes.hpp"
#include "../io.hpp"
#include "../json_output.hpp"
#include "../project_ops.hpp"
#include "../project_state.hpp"

#include <cstdlib>
#include <stdexcept>
#include <string>
#include <type_traits>
#include <typeindex>
#include <unordered_map>
#include <utility>
#include <vector>

namespace bambu_cli {

// Override map for run_mutation's exception->ExitCode dispatch. Keyed on
// the dynamic std::type_index of the thrown exception. Value is
// (exit_code, error_code_string) passed to std::exit / emit_error.
//
// When empty (the default), run_mutation uses Bambu's built-in mapping:
//   FileNotFoundError     -> exit 2 / "file_not_found"
//   BadConfigError        -> exit 4 / "bad_config"
//   DuplicateNameError    -> exit 5 / "duplicate_name"
//   InvariantViolation    -> exit 8 / "invariant_violation"
//   PlacementFailure      -> exit 9 / "placement_failure"
//   std::invalid_argument -> exit 1 / "usage_error"
//   std::out_of_range     -> exit 6 / "unknown_reference"
//   (catch-all base)      -> exit 3 / "parse_failure"
using MutationExceptionMap =
    std::unordered_map<std::type_index, std::pair<int, std::string>>;

// What a data-returning mutator gives back: the success message and the
// JSON `data` payload emit_ok puts in the envelope (null omits it).
struct MutationOutput {
    std::string    message;
    nlohmann::json data;
};

namespace mutation_detail {
template <typename Mutator>
inline constexpr bool returns_output_v = std::is_same_v<
    std::decay_t<std::invoke_result_t<Mutator&, ProjectState&>>, MutationOutput>;

// Show <notes> with the result: a "note: " line each in text mode, entries of
// data.notes in JSON mode, after any the command put there itself.
inline void add_notes(OutputMode mode, const std::vector<std::string>& notes, MutationOutput& result)
{
    for (const std::string& note : notes) {
        if (mode == OutputMode::Json) result.data["notes"].push_back(note);
        else result.message += "\nnote: " + note;
    }
}
} // namespace mutation_detail

// Data-returning mutator: returns MutationOutput; its data goes into the
// JSON envelope's `data`.
template <typename Mutator,
          std::enable_if_t<mutation_detail::returns_output_v<Mutator>, int> = 0>
void run_mutation(OutputMode mode,
                  const std::string& in_path,
                  const std::string& out_path,
                  Mutator&& mut,
                  const MutationExceptionMap& overrides = {},
                  bool save = true)
{
    ProjectState state;
    IoResult lr = load_project(in_path, state);
    if (!lr.ok) {
        emit_error(mode, lr.error_code, lr.error_message);
        std::exit(lr.exit_code);
    }

    MutationOutput result;
    try {
        // Any command can make an object's variable layer heights stop
        // fitting, and Bambu Studio drops them without a word.
        const std::vector<LayerHeightFacts> before = snapshot_layer_heights(state);
        result = mut(state);
        mutation_detail::add_notes(mode, state.notes, result);
        mutation_detail::add_notes(mode, layer_height_notes(before, state), result);
    } catch (const std::exception& e) {
        auto d = bambu_cli::exception_dispatch::dispatch(e, overrides);
        emit_error(mode, d.code, d.message);
        std::exit(d.exit_code);
    }

    if (save) {
        const std::string& out = out_path.empty() ? in_path : out_path;
        IoResult sr = save_project(state, out);
        if (!sr.ok) {
            emit_error(mode, sr.error_code, sr.error_message);
            std::exit(sr.exit_code);
        }
    }

    emit_ok(mode, "ok", result.message, result.data);
}

// Message-only mutator: returns the success message (std::string).
template <typename Mutator,
          std::enable_if_t<!mutation_detail::returns_output_v<Mutator>, int> = 0>
void run_mutation(OutputMode mode,
                  const std::string& in_path,
                  const std::string& out_path,
                  Mutator&& mut,
                  const MutationExceptionMap& overrides = {},
                  bool save = true)
{
    run_mutation(mode, in_path, out_path,
                 [&mut](ProjectState& state) { return MutationOutput{mut(state), nullptr}; },
                 overrides, save);
}

} // namespace bambu_cli
