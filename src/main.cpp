#include <execinfo.h>
#include <signal.h>

#include <cstring>
#include <string>

#include "sound/fft.hpp"
#include "lib/logging.hpp"
#include "lib/macros.hpp"

int main_loop();

// Forward-declared from main_loop.cpp so main.cpp doesn't have to pull in the
// full ``main.hpp`` transitive include chain (event_storage etc.), which would
// change static-initialisation order and breaks startup.
void set_gui_socket_path(const std::string& path);
void set_dmx_out_disabled(bool disabled);
void set_xtouch_interfacing_disabled(bool disabled);

static void print_usage(const char* progname) {
    fprintf(stderr,
            "Usage: %s [options]\n"
            "  -s, --socket-path <path>   Unix-domain socket path for the GUI/IPC server\n"
            "                             (default: /tmp/fish.sock).\n"
            "      --disable-dmx-out      Skip all DMX universe output and leave the ArtNet\n"
            "                             UDP client uninitialised (port 6454 stays free).\n"
            "                             Universe registration, filter execution and the\n"
            "                             editor's DMX read requests continue to work.\n"
            "      --disable-xtouch-interfacing\n"
            "                             Skip X-Touch hardware enumeration and open no MIDI\n"
            "                             ports. Bank sets, fader columns and editor-sourced\n"
            "                             fader updates continue to be tracked in-memory so\n"
            "                             show files using fader input filters load normally.\n"
            "                             The fish.builtin.xtouchgpio event source stays\n"
            "                             registered (fires no events without hardware).\n"
            "                             Intended for background preview-only fish processes\n"
            "                             running alongside a live fish.\n"
            "  -v, --verbose              Enable debug-level logging (default: info).\n"
            "  -h, --help                 Show this help text and exit.\n",
            progname);
}

void segv_handler(int sig) {
    // unfortunately this needs to be plain C
    void *bt_array[10];
    size_t size;

    // get void*'s for all entries on the stack
    size = backtrace(bt_array, 10);

    // print out all the frames to stderr
    fprintf(stderr, "Error: signal %d, handled with base exception handler:\n", sig);
    backtrace_symbols_fd(bt_array, size, STDERR_FILENO);
    exit(1);
}

int main(int argc, char* argv[], char* env[]) {
	MARK_UNUSED(env);

    bool verbose = false;

    for (int i = 1; i < argc; ++i) {
        const char* arg = argv[i];
        if (std::strcmp(arg, "-s") == 0 || std::strcmp(arg, "--socket-path") == 0) {
            if (i + 1 >= argc) {
                fprintf(stderr, "Error: %s requires a path argument.\n", arg);
                print_usage(argv[0]);
                return 2;
            }
            set_gui_socket_path(std::string(argv[++i]));
        } else if (std::strcmp(arg, "--disable-dmx-out") == 0) {
            set_dmx_out_disabled(true);
        } else if (std::strcmp(arg, "--disable-xtouch-interfacing") == 0) {
            set_xtouch_interfacing_disabled(true);
        } else if (std::strcmp(arg, "-v") == 0 || std::strcmp(arg, "--verbose") == 0) {
            verbose = true;
        } else if (std::strcmp(arg, "-h") == 0 || std::strcmp(arg, "--help") == 0) {
            print_usage(argv[0]);
            return 0;
        } else {
            fprintf(stderr, "Error: unknown argument %s\n", arg);
            print_usage(argv[0]);
            return 2;
        }
    }

    signal(SIGSEGV, segv_handler);

	spdlog::set_level(verbose ? spdlog::level::debug : spdlog::level::info);

    dmxfish::audio::train_fft();

	auto ret_code = main_loop();
	::spdlog::debug("Main End");
	return ret_code;
}
