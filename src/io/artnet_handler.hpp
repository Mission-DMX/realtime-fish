#pragma once

#include <forward_list>
#include <functional>
#include <map>
#include <memory>
#include <sstream>
#include <string>

#include "dmx/artnet_universe.hpp"
#include "dmx/universe.hpp"
#include "lib/logging.hpp"
#include "net/socketaddress.hpp"
#include "net/udp_client.hpp"
#include "net/client_factory.hpp"
#include "io/io_exception.hpp"

namespace dmxfish::io {

	class artnet_handler {
		private:
			struct node_registry{
				int internal_universe_id;
				uint16_t device_universe_id;
				uint8_t sequence_number;
				rmrf::net::socketaddr node_address;
				std::shared_ptr<::dmxfish::dmx::artnet_universe> ptr;

				node_registry(int _id, uint16_t _device_universe_id, rmrf::net::socketaddr _node_address, std::shared_ptr<::dmxfish::dmx::artnet_universe> _ptr)
					: internal_universe_id(_id), device_universe_id(_device_universe_id),
					  sequence_number(1), node_address(_node_address), ptr(_ptr) { }
			};

			std::map<int, node_registry> nodes;
			std::shared_ptr<rmrf::net::udp_client> client;

			void udp_incomming_cb(const rmrf::net::iorecord& packet) {
				// Don't do anything with data and source yet, Later implement RDM, POLL_REPLY and SYNC
				::spdlog::warn("Got incomming Art-Net packet of size {0} from {1}.", packet.size(), packet.get_address().str());
			}
		public:
			artnet_handler(const std::string& binding_interface_description, bool bind_udp = true) : nodes{}, client{nullptr} {
				if (!bind_udp) {
					// ``--disable-dmx-out`` path: the handler acts as a universe registry
					// only (so DMX reads keep working), but never binds UDP port 6454 or
					// transmits packets.
					return;
				}
				this->client = client_factory_construct_udp_client(rmrf::net::get_first_general_socketaddr(binding_interface_description, 6454, rmrf::net::socket_t::UDP),
																   std::bind(&artnet_handler::udp_incomming_cb, this, std::placeholders::_1));
				if(!client) {
					throw io_exception("Unable to construct UDP client.");
				}
			}

			void push_universe(::dmxfish::dmx::artnet_universe& u) {
				if (!this->client) {
					// DMX output disabled — nothing to send.
					return;
				}
				auto record = this->nodes.find(u.getID()); // this is slow, perhaps find a better way
				if(record == this->nodes.end()) {
					throw std::invalid_argument("This universe was not registered with this artnet_handler.");
				}
				if (client->get_write_queue_backlog_size() > 4 * this->nodes.size()) {
					::spdlog::error("Discarding ArtNet packet for universe {} as network write cannot keep up!", u.getID());
					return;
				}
				u.update_sequence_number(++record->second.sequence_number == 0 ? ++record->second.sequence_number : record->second.sequence_number);
				this->client->send_packet(record->second.node_address, u.prep_and_get_packet());
			}

			std::shared_ptr<::dmxfish::dmx::artnet_universe> get_or_create_universe(const int id, const rmrf::net::socketaddr& addr, const uint16_t device_universe_id) {
				auto record = this->nodes.find(id);
				if (record == this->nodes.end()) {
					auto u = std::make_shared<::dmxfish::dmx::artnet_universe>(id, device_universe_id);
					node_registry r{id, device_universe_id, addr, u};
					this->nodes.insert({id, r});
					return u;
				}
				if (record != this->nodes.end() && (record->second.node_address != addr || record->second.device_universe_id != device_universe_id)) {
					const auto seq = record->second.sequence_number;
					record->second = node_registry(id, device_universe_id, addr, record->second.ptr);
					record->second.sequence_number = seq;
				}
				return record->second.ptr;
			}

			std::shared_ptr<::dmxfish::dmx::artnet_universe> get_universe(const int id) {
				auto record = this->nodes.find(id);
				if (record == this->nodes.end()) {
					return nullptr;
				}
				return record->second.ptr;
			}


			std::string get_destination_description(const int id) const {
				const auto record = this->nodes.find(id);
				if (record == this->nodes.end()) {
					return "ArtNet (not registered)";
				}
				std::stringstream ss;
				ss << "ArtNet " << record->second.node_address.str()
				   << " universe " << record->second.device_universe_id;
				return ss.str();
			}

			bool unlink_universe(const int id) {
				if(!nodes.contains(id)) {
					return false;
				}
				nodes.erase(id);
				return true;
			}
	};

}

// TODO add support for ArtRdm, ArtSync and ArtPoll
