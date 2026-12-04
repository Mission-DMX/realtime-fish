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

// Override the Unix-domain socket path used by the GUI/IPC connection handler.
// Must be called before ``construct_managers()`` / ``main_loop()`` — i.e. from
// ``main()`` after argv parsing. Defaults to ``/tmp/fish.sock`` when unset.
void set_gui_socket_path(const std::string& path);
const std::string& get_gui_socket_path();