// bambu-cli — composes .3mf project files for Bambu Studio.
// v1 entry point. Subcommands registered in commands/*.cpp.

// Boost.Log first: libslic3r's Log.hpp sets <boost/log/trivial.hpp>'s include
// guard to keep boost's BOOST_LOG_TRIVIAL out, so trivial.hpp must be seen
// before any libslic3r header for boost::log::trivial::severity to exist here.
#include <boost/core/null_deleter.hpp>
#include <boost/log/core.hpp>
#include <boost/log/expressions.hpp>
#include <boost/log/sinks/sync_frontend.hpp>
#include <boost/log/sinks/text_ostream_backend.hpp>
#include <boost/log/trivial.hpp>
#include <boost/make_shared.hpp>
#include <boost/nowide/args.hpp>
#include <boost/nowide/cenv.hpp>
#include <boost/nowide/integration/filesystem.hpp>

#include "extern/CLI11/CLI11.hpp"
#include "exception_dispatch.hpp"
#include "exit_codes.hpp"
#include "json_output.hpp"

#include <iostream>
#include <cstdlib>
#include <cstring>
#include <boost/filesystem.hpp>
#include <libslic3r/Log.hpp>
#include <libslic3r/Utils.hpp>

namespace bambu_cli {
void register_project_subcommands(CLI::App& app, OutputMode* mode_out);
void register_inspect_subcommands(CLI::App& app, OutputMode* mode_out);
void register_plate_subcommands(CLI::App& app, OutputMode* mode_out);
void register_object_subcommands(CLI::App& app, OutputMode* mode_out);
void register_config_subcommands(CLI::App& app, OutputMode* mode_out);
}

namespace {

// libslic3r logs through Boost.Log. With no sink installed, Boost.Log's
// fallback sink prints every record to STDOUT, where it corrupts --json
// output (plate arrange logs an error about the unset resources dir). Route
// records to stderr instead, and keep them quiet unless --verbose: the
// default level is fatal-only, --verbose raises it to info.
void install_stderr_log_sink() {
    namespace logging = boost::log;
    namespace sinks   = boost::log::sinks;
    namespace expr    = boost::log::expressions;
    using backend_t   = sinks::text_ostream_backend;
    auto backend = boost::make_shared<backend_t>();
    backend->add_stream(boost::shared_ptr<std::ostream>(&std::clog, boost::null_deleter()));
    backend->auto_flush(true);
    auto sink = boost::make_shared<sinks::synchronous_sink<backend_t>>(backend);
    sink->set_formatter(expr::stream << "bambu-cli: [" << logging::trivial::severity
                                     << "] " << expr::smessage);
    logging::core::get()->add_sink(sink);
}

constexpr unsigned LOG_LEVEL_DEFAULT = 0;  // fatal only
constexpr unsigned LOG_LEVEL_VERBOSE = 3;  // fatal, error, warning, info

} // namespace

int main(int argc, char** argv) {
    // Windows hands main() its arguments in the ANSI code page, which mangles
    // any character outside it (and libslic3r's file I/O expects UTF-8).
    // Re-read the command line as UTF-16 and convert it to UTF-8. A no-op
    // elsewhere. Must outlive every use of argv.
    boost::nowide::args utf8_args(argc, argv);
    // ...and make boost::filesystem::path treat narrow strings as UTF-8 too,
    // as the GUI does at startup (BambuStudio.cpp).
    boost::nowide::nowide_filesystem();

    install_stderr_log_sink();
    Slic3r::set_logging_level(LOG_LEVEL_DEFAULT);

    // Initialise temp dir so Model::get_backup_path() doesn't write to "/"
    std::string tmp;
    if (const char* env = boost::nowide::getenv("TMPDIR"))
        tmp = env;
    else
        tmp = boost::filesystem::temp_directory_path().string();
    Slic3r::set_temporary_dir(tmp);

    CLI::App app{"bambu-cli -- compose .3mf project files for Bambu Studio"};
    app.set_version_flag("--version", "bambu-cli 0.1.0");

    bambu_cli::OutputMode mode = bambu_cli::OutputMode::Text;

    // Use add_flag_callback so mode is set during parse, BEFORE subcommand callbacks fire.
    app.add_flag_callback("--json", [&]() { mode = bambu_cli::OutputMode::Json; },
                          "emit machine-readable JSON Shape A");

    // --verbose shows libslic3r's own log records (info and above) on
    // stderr. It does not add per-stage progress output of the CLI's own.
    // Like --json it must come before the command group.
    app.add_flag_callback("--verbose",
                          []() { Slic3r::set_logging_level(LOG_LEVEL_VERBOSE); },
                          "print libslic3r log messages (info and above) to stderr");

    bambu_cli::register_project_subcommands(app, &mode);
    bambu_cli::register_inspect_subcommands(app, &mode);
    bambu_cli::register_plate_subcommands(app, &mode);
    bambu_cli::register_object_subcommands(app, &mode);
    bambu_cli::register_config_subcommands(app, &mode);

    // Subcommands execute inside parse() via CLI11 callbacks, so this is
    // the process-wide exception boundary. CLI::ParseError keeps CLI11's
    // own handling (what the bare CLI11_PARSE macro did); everything else
    // is a last-resort backstop so no exception — e.g. an unexpected
    // boost::filesystem_error from a disk-level failure — ever escapes to
    // std::terminate (abort exit code, no error envelope).
    try {
        app.parse(argc, argv);
    } catch (const CLI::CallForHelp& e) {
        return app.exit(e);          // --help is not an error: exit 0
    } catch (const CLI::CallForAllHelp& e) {
        return app.exit(e);
    } catch (const CLI::CallForVersion& e) {
        return app.exit(e);          // --version likewise
    } catch (const CLI::ParseError& e) {
        // Real usage errors: CLI11's own exit codes (RequiredError = 106,
        // ExtrasError = 108, ...) and plain-text usage dump violate the
        // documented exit-code table (1 = usage_error) and the --json
        // contract. Remap to exit 1 + Shape A envelope. `mode` may not be
        // set yet if parsing failed before the --json flag was processed,
        // so scan argv directly.
        bambu_cli::OutputMode err_mode = mode;
        for (int i = 1; i < argc; ++i)
            if (std::strcmp(argv[i], "--json") == 0)
                err_mode = bambu_cli::OutputMode::Json;
        std::string msg = e.what();
        bambu_cli::emit_error(err_mode, "usage_error",
                              msg.empty() ? e.get_name() : msg);
        return bambu_cli::to_int(bambu_cli::ExitCode::usage_error);
    } catch (const std::exception& e) {
        auto d = bambu_cli::exception_dispatch::dispatch(e);
        bambu_cli::emit_error(mode, d.code, d.message);
        return d.exit_code;
    } catch (...) {
        bambu_cli::emit_error(mode, "invalid_state",
                              "unhandled non-standard exception");
        return 7;
    }

    if (app.get_subcommands().empty()) {
        std::cout << app.help() << std::endl;
        return 0;
    }
    return 0;
}
