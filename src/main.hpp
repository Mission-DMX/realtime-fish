#pragma once

#include <memory>

#include "io/iomanager.hpp"
#include "events/event_storage.hpp"

// TODO we should only declare the existance of IOManager and event_storage here making sure that we do not include too many things here

std::shared_ptr<dmxfish::io::IOManager> get_iomanager_instance();

// only for testing purposes (and used in main_loop(), but only there!)
void construct_managers();
void destruct_managers();

std::shared_ptr<dmxfish::events::event_storage> get_event_storage_instance();

/** Override the Unix-domain socket path used by the GUI/IPC connection handler.
 * Must be called before ``construct_managers()`` / ``main_loop()`` — i.e. from
 * ``main()`` after argv parsing. Defaults to ``/tmp/fish.sock`` when unset.
 */
void set_gui_socket_path(const std::string& path);
const std::string& get_gui_socket_path();

/** Disable all DMX universe output (``--disable-dmx-out``).
 *
 * When set, ``publish_universe_update()`` becomes a no-op and the ArtNet UDP
 * client is never constructed — so port 6454 stays free. Universe registration,
 * filter execution and the editor's ``REQUEST_DMX_DATA`` read path are
 * unaffected: universes still live in memory and their current values can still
 * be queried. Intended for parallel unit tests (each worker spawns a fish that
 * must not fight the real one on port 6454) and for the planned preview-only
 * background fish that generates visualizer data without disturbing live DMX.

 * Must be called from ``main()`` before ``construct_managers()``.
 */
void set_dmx_out_disabled(bool disabled);
bool is_dmx_out_disabled();

/** Disable X-Touch hardware interfacing (``--disable-xtouch-interfacing``).
 *
 * When set, ``main_loop()`` skips ALSA device enumeration, X-Touch MIDI
 * connection, LCD initialisation, and registration of the
 * ``xtouch_gpio_event_sender`` event source (``fish.builtin.xtouchgpio``). No
 * ``desk`` instance is constructed, so bank-set IPC messages are silently
 * ignored by ``IOManager`` (its ``control_desk_handle`` nullptr guards already
 * cover this). Intended for background preview-only fish processes that run
 * alongside a live fish owning the hardware.
 *
 * Must be called from ``main()`` before ``main_loop()``.
 */
void set_xtouch_interfacing_disabled(bool disabled);
bool is_xtouch_interfacing_disabled();