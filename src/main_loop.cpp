#include "main.hpp"

#include <chrono>
#include <cstdlib>
#include <memory>
#include <signal.h>
#include <unistd.h>
#include <thread>

#include "lib/logging.hpp"
#include "lib/macros.hpp"

#include "global_vars.hpp"

#include "rmrf-net/client_factory.hpp"
#include "rmrf-net/ioqueue.hpp"

#include "io/universe_sender.hpp"

#include "rmrf-net/client_factory.hpp"
#include "rmrf-net/ioqueue.hpp"


#include "rmrf-net/tcp_client.hpp"
#include "stdin_watcher.hpp"

#include "lib/macros.hpp"
COMPILER_SUPRESS("-Wuseless-cast")
#include "proto_src/RealTimeControl.pb.h"
#include "proto_src/MessageTypes.pb.h"
COMPILER_RESTORE("-Wuseless-cast")

#include "control_desk/desk.hpp"
#include "control_desk/device_enumeration.hpp"
#include "control_desk/bank_column.hpp"
#include "io/iomanager.hpp"

static std::shared_ptr<dmxfish::io::IOManager> manager = nullptr;
static std::shared_ptr<dmxfish::events::event_storage> event_storage = nullptr;
static std::shared_ptr<runtime_state_t> run_time_state = nullptr;
static std::string gui_socket_path = "/tmp/fish.sock";
static bool dmx_out_disabled = false;
static bool xtouch_interfacing_disabled = false;

void set_gui_socket_path(const std::string& path) {
    gui_socket_path = path;
}

const std::string& get_gui_socket_path() {
    return gui_socket_path;
}

void set_dmx_out_disabled(bool disabled) {
    dmx_out_disabled = disabled;
}

bool is_dmx_out_disabled() {
    return dmx_out_disabled;
}

void set_xtouch_interfacing_disabled(bool disabled) {
    xtouch_interfacing_disabled = disabled;
}

bool is_xtouch_interfacing_disabled() {
    return xtouch_interfacing_disabled;
}

static void dispatch_stdin_command(const std::string& cmd) {
    if (cmd == "stop") {
        if (run_time_state && run_time_state->running) {
            run_time_state->running = false;
            ::spdlog::info("Stopping server from stdin command.");
        }
    } else if (cmd == "help") {
        ::spdlog::info("Supported stdin commands:");
        ::spdlog::info("  stop            Shut the server down gracefully.");
        ::spdlog::info("  list-universes  Print all configured universes (ID + output destination).");
        ::spdlog::info("  list-banksets   Print all configured bank sets and their columns (type + UUID).");
        ::spdlog::info("  help            Show this list.");
    } else if (cmd == "list-universes") {
        const auto universes = dmxfish::io::get_universe_list();
        bool any = false;
        for (const auto& weak_u : universes) {
            if (auto u = weak_u.lock()) {
                any = true;
                ::spdlog::info("Universe {}: {}", u->getID(), dmxfish::io::describe_universe_output(*u));
            }
        }
        if (!any) {
            ::spdlog::info("No universes configured.");
        }
    } else if (cmd == "list-banksets") {
        auto iom = get_iomanager_instance();
        if (!iom) {
            ::spdlog::info("No bank sets configured.");
            return;
        }
        const auto sets = iom->list_bank_sets();
        if (sets.empty()) {
            ::spdlog::info("No bank sets configured.");
            return;
        }
        for (const auto& bs : sets) {
            ::spdlog::info("Bank set '{}' ({} column(s)):", bs.id, bs.columns.size());
            for (const auto& col : bs.columns) {
                ::spdlog::info("  {} {}", dmxfish::control_desk::to_string(col.second), col.first);
            }
        }
    } else {
        ::spdlog::warn("Unknown command '{}'. Type 'help' for a list of supported commands.", cmd);
    }
}

void setup_sigint_handler() {
    struct sigaction sigIntHandler;
    sigIntHandler.sa_handler = [](int signal){
        if (signal != SIGINT && signal != SIGTERM && signal != SIGHUP) {
            return;
        }
        if(run_time_state->running) {
            run_time_state->running = false;
            ::spdlog::info("Stopping server gently now (signal {}). Press CRTL-C again to force kill the server (Warning: this would interrupt the cleanup and should be used as a last resort).", signal);
        } else if (signal == SIGINT) {
            ::spdlog::error("Force stopping the server now! No further resource cleanup is performed!");
            exit(signal);
        }
    };
    sigemptyset(&sigIntHandler.sa_mask);
    sigaddset(&sigIntHandler.sa_mask, SIGINT);
    sigaddset(&sigIntHandler.sa_mask, SIGTERM);
    sigaddset(&sigIntHandler.sa_mask, SIGHUP);
    sigIntHandler.sa_flags = 0;
    sigaction(SIGINT, &sigIntHandler, NULL);
    sigaction(SIGTERM, &sigIntHandler, NULL);
    sigaction(SIGHUP, &sigIntHandler, NULL);
}


void push_updates_to_ui(std::shared_ptr<runtime_state_t> t, unsigned long c_time) {
	auto msg = std::make_shared<missiondmx::fish::ipcmessages::current_state_update>();
	msg->set_current_state(t->running?(t->is_direct_mode?(::missiondmx::fish::ipcmessages::RM_DIRECT):(::missiondmx::fish::ipcmessages::RM_FILTER)):(::missiondmx::fish::ipcmessages::RM_STOP));
	msg->set_showfile_apply_state(manager->get_show_file_loading_state());
	if (t->is_direct_mode) {
		msg->set_current_scene(-1);
	} else if(auto s = manager->get_active_show(); s != nullptr) {
		msg->set_current_scene(s->get_current_scene_id());
	} else {
		msg->set_current_scene(-2);
	}
	msg->set_last_cycle_time((int32_t) c_time);
	msg->set_last_error(manager->get_latest_error());
	manager->push_msg_to_all_gui(*msg.get(), ::missiondmx::fish::ipcmessages::MSGT_CURRENT_STATE_UPDATE);
}


void perform_main_update(std::shared_ptr<runtime_state_t> t, std::unique_ptr<dmxfish::control_desk::desk> control_desk) {
	namespace stdc = std::chrono;
	manager->set_control_desk_handle(std::move(control_desk));
	while (t->running) {
		const auto start_time = stdc::system_clock::now().time_since_epoch();
		manager->update_control_desk();
        event_storage->swap_buffers();
		if (t->is_direct_mode) {
			// TODO fetch and apply updates from FPGA, also send values to GUI
		} else {
			if(auto sptr = manager->get_active_show(); sptr != nullptr) {
				try {
					sptr->run_cycle_update();
				} catch (const std::exception& e) {
					manager->set_latest_error(e.what());
					manager->mark_show_file_execution_error();
					::spdlog::error("Show file eval failed: {}", e.what());
				}
			}
		}

		dmxfish::io::push_all_registered_universes();


		// stop timer and wait 2ms until next cycle
		const auto end_time = stdc::system_clock::now().time_since_epoch();

		const auto cycle_time = (end_time - start_time);
		const auto cycle_time_ms = std::chrono::duration_cast<std::chrono::milliseconds>(cycle_time).count();
		push_updates_to_ui(t, cycle_time_ms);

		if(cycle_time_ms < 18)
			std::this_thread::sleep_for(stdc::milliseconds(18) - cycle_time);
	}
	manager->set_control_desk_handle(nullptr);
}

int main_loop() {

	GOOGLE_PROTOBUF_VERIFY_VERSION;

    reset_start_time();
	run_time_state = std::make_shared<runtime_state_t>();

	stdin_watcher sin_w([](const std::string& line){
		dispatch_stdin_command(line);
	});

	setup_sigint_handler();

    if (is_dmx_out_disabled()) {
        ::spdlog::warn("--disable-dmx-out is set: all DMX universe output is suppressed. Fish will not drive ArtNet, FTDI or ioboard hardware.");
    }

    construct_managers();

	std::list<std::pair<std::string, dmxfish::control_desk::midi_device_id>> input_devices;
	if (is_xtouch_interfacing_disabled()) {
		::spdlog::warn("--disable-xtouch-interfacing is set: X-Touch hardware will not be enumerated and no MIDI ports will be opened. Bank sets, fader columns and editor-sourced fader updates are still tracked in-memory so show files using fader input filters load normally.");
	} else {
		input_devices = dmxfish::control_desk::enumerate_control_devices();
	}
	auto control_desk = std::make_unique<dmxfish::control_desk::desk>(std::move(input_devices));

	::spdlog::info("Fish started. Type 'stop' to shut down, or 'help' for a list of stdin commands. Press Ctrl+C to interrupt.");

	perform_main_update(run_time_state, std::move(control_desk));

    destruct_managers();

	run_time_state = nullptr;
	return 0;
}

std::shared_ptr<dmxfish::io::IOManager> get_iomanager_instance() {
    return manager;
}

// only for testing purposes (and used in main_loop(), but only there!)
void construct_managers() {
    manager = std::make_shared<dmxfish::io::IOManager>(run_time_state, true);
    manager->start();
    event_storage = std::make_shared<dmxfish::events::event_storage>();
}

// only for testing purposes (and used in main_loop(), but only there!)
void destruct_managers() {
    manager = nullptr;
    event_storage = nullptr;
}

std::shared_ptr<dmxfish::events::event_storage> get_event_storage_instance() {
    return event_storage;
}
