//
// Created by Doralitze on 11.05.25.
// SPDX-License-Identifier: GPL-3.0-or-later
//

#include "audioinput_event_source.hpp"

#include <algorithm>
#include <cmath>
#include <limits>

#include <sched.h>
#include <unistd.h>

#include "events/event.hpp"
#include "events/event_storage.hpp"
#include "sound/BTrack.hpp"
#include "sound/pulse.hpp"

#include "lib/logging.hpp"
#include "main.hpp"

#include "proto_src/MessageTypes.pb.h"
#include "proto_src/FilterMode.pb.h"

namespace dmxfish::audio {

    audioinput_event_source::audioinput_event_source() {

    }

    audioinput_event_source::~audioinput_event_source() {
        this->running = false;
        if (this->thread.has_value()) {
            this->thread->join();
        }
    }

    missiondmx::fish::ipcmessages::event_sender audioinput_event_source::encode_proto_message() const {
        auto msg = event_source::encode_proto_message();
        msg.set_type("fish.builtin.audioextract");
        auto conf = msg.mutable_configuration();
        conf->operator[]("dev") = this->sound_dev_file;
        conf->operator[]("high_cut") = std::to_string(this->high_cutoff_frequency);
        conf->operator[]("low_cut") = std::to_string(this->low_cutoff_frequency);
        conf->operator[]("magnitude") = std::to_string(this->trigger_magnitude);
        conf->operator[]("fft_window_size") = "1024";
        conf->operator[]("channel_count") = std::to_string(this->channel_count);
        conf->operator[]("sampler_rate") = std::to_string(this->sampler_rate);
        conf->operator[]("sample_duration") = std::to_string(this->record_block_duration_ms);
        // Kept for backwards-compatibility with existing scene configs that still carry this key.
        // The ALSA capture path has been removed; the setting is reported as false and ignored.
        conf->operator[]("use_alsa_directly") = "false";
        return msg;
    }

    bool audioinput_event_source::update_conf_from_message(const missiondmx::fish::ipcmessages::event_sender &msg) {
        auto conf = msg.configuration();
        ::spdlog::debug("Received AudioExtract configuration command.");
        if (conf.contains("high_cut")) {
            this->high_cutoff_frequency = std::stoi(conf["high_cut"]);
        }
        if (conf.contains("low_cut")) {
            this->low_cutoff_frequency = std::stoi(conf["low_cut"]);
        }
        if (conf.contains("magnitude")) {
            this->trigger_magnitude = std::stod(conf["magnitude"]);
        }
        const auto new_channel_count = conf.contains("channel_count") ? std::stoi(conf["channel_count"])
                                                                      : this->channel_count;
        const auto new_sampler_rate = conf.contains("sampler_rate") ? std::stoi(conf["sampler_rate"])
                                                                    : this->sampler_rate;
        const auto new_duration = conf.contains("sample_duration") ? std::stoi(conf["sample_duration"])
                                                                   : this->record_block_duration_ms;
        if (conf.contains("use_alsa_directly") && conf["use_alsa_directly"] == "true") {
            ::spdlog::warn("The 'use_alsa_directly' option is no longer supported. "
                           "Falling back to the PulseAudio capture path.");
        }
        // Capture-affecting settings: if any of these change we must tear the
        // recorder thread down and restart it. Everything else (GUI debug
        // flag, filter cutoffs, trigger magnitude) is applied in-place and
        // must not trigger a restart.
        const bool capture_settings_unchanged =
            conf["dev"] == this->sound_dev_file
            && this->channel_count == new_channel_count
            && this->sampler_rate == new_sampler_rate
            && this->record_block_duration_ms == new_duration;
        if (!capture_settings_unchanged) {
            this->running = false;
            if (this->thread.has_value()) {
                this->thread->join();
            }
            this->sound_dev_file = conf.contains("dev") ? conf["dev"] : "default";
            this->channel_count = new_channel_count;
            this->sampler_rate = new_sampler_rate;
            this->record_block_duration_ms = new_duration;
            if (this->sound_dev_file == "") {
                ::spdlog::info("Stopping audio analysis.");
                this->thread = std::nullopt;
            } else {
                this->running = true;
                ::spdlog::debug("Spawning audio extractor using Pulse API.");
                this->thread = std::thread(&audioinput_event_source::update_task_pulse, this);
            }
        }
        // Always delegate to the base so that fields it owns — notably the
        // GUI debug flag — pick up updates even on the no-restart fast path.
        return dmxfish::events::event_source::update_conf_from_message(msg);
    }

    bool audioinput_event_source::common_init() {
        if (!this->running) {
            ::spdlog::info("Leaving audio extraction thread early.");
            return false;
        } else {
            ::spdlog::debug("Starting new audio extraction thread");
        }

        if (this->channel_count < 1) {
            ::spdlog::error("Beat analysis requires at least 1 input channel. {} were configured.",
                            this->channel_count);
            return false;
        }
        return true;
    }

    void try_increase_thread_priority() {
        struct sched_param param;
	param.sched_priority = 75;
	const auto thread_id = gettid();
	if (thread_id == -1) {
            return;
	}
        if (sched_setscheduler(thread_id, SCHED_RR, &param) != 0) {
            ::spdlog::error("Failed to set BPM extract thread prio.");
        }
    }

    template<typename T>
    T min(const std::vector<T> b) {
        T min_value = b.at(0);
        for (auto& v : b) {
            if (v < min_value) {
                min_value = v;
            }
        }
        return min_value;
    }

    template<typename T>
    T max(const std::vector<T> b) {
        T max_value = b.at(0);
        for (auto& v : b) {
            if (v > max_value) {
                max_value = v;
            }
        }
        return max_value;
    }

    template<typename T>
    T avg(const std::vector<T> b) {
        T value = 0;
        for (auto& v : b) {
            value += v >= 0 ? v : v * (-1);
        }
        return value / b.size();
    }

    void audioinput_event_source::update_task_pulse() {
        if (!this->common_init()) { return; }
        using namespace YukiWorkshop;

        SimplePA::Recorder r;
        r.set_name("fish.builtin.audioextract");
        r.set_device(this->sound_dev_file);
        r.set_sample_spec({PA_SAMPLE_S32LE, this->sampler_rate, this->channel_count});
        try {
            r.open();

            const auto latency = (this->sampler_rate * this->record_block_duration_ms) / 1000;
            const auto channel_count = this->channel_count;
            ::spdlog::info("Opened sound device for analysis. Method: Pulse, Hop Size: 512, Frame Size: {} (Recommended: 1024. Use the sample_duration parameter to adjust this.)", latency);
            std::vector<int32_t> in_buf;
            std::vector<double> out_buf;
            in_buf.reserve(channel_count * latency);
            out_buf.reserve(latency);
            for (auto i = 0; i < channel_count * latency; i++) {
                in_buf.push_back(0);
            }
            for (auto i = 0; i < latency; i++) {
                out_buf.push_back(0.0);
            }
            BTrack b(512, out_buf.size());
            auto event_storage = get_event_storage_instance();
            try_increase_thread_priority();

            // ~1 s of RMS history, computed from the configured frame duration.
            // A full second of memory keeps the detector steady through the
            // natural quiet beats of a waltz (oom-pah-pah has very soft 2/3
            // beats) while still reacting within a second to actual silence.
            const size_t rms_window_len =
                std::max<size_t>(1, 1000 / std::max<unsigned short>(1, this->record_block_duration_ms));
            this->rms_window.assign(rms_window_len, 0.0);
            this->rms_window_idx = 0;
            this->in_silence = true;

            while (this->running) {
                r.record(in_buf.data(), in_buf.size());
                for (int i = 0; i < latency; i++) {
                    double avg = 0.0;
                    for (int j = 0; j < channel_count; j++) {
                        avg += (in_buf[(channel_count * i) + j] / (std::numeric_limits<int32_t>::max() / 1000));
                    }
                    out_buf[i] = avg / channel_count;
                }
                //::spdlog::debug("Min/Mav/Avg: {}/{}/{}", min(out_buf), max(out_buf), avg(out_buf));
                b.processAudioFrame(out_buf.data());
                const auto has_beat = b.beatDueInCurrentFrame();

                // function 0: free-running metronome from BTrack's tempo prediction.
                // Not silence-gated — downstream consumers rely on this ticking at the
                // locked tempo even across quiet passages.
                if (has_beat) {
                    //::spdlog::debug("Sending Event: {}:0", this->get_sender_id());
                    dmxfish::events::event e(dmxfish::events::event_type::SINGLE_TRIGGER,
                                             dmxfish::events::event_sender_t { this->get_sender_id(), 0 });
                    event_storage->insert_event(e);
                }

                // Silence detector: compute per-frame RMS, keep a rolling
                // ring buffer, and track the maximum over the window.
                // Max-based (not mean-based) because waltzes have a loud
                // downbeat flanked by two soft beats — the mean can easily
                // dip below the gate mid-bar, but the loud downbeat is
                // always visible within the last second of history.
                double sum_sq = 0.0;
                for (const auto v : out_buf) sum_sq += v * v;
                const double frame_rms = std::sqrt(sum_sq / out_buf.size());
                this->rms_window[this->rms_window_idx] = frame_rms;
                this->rms_window_idx = (this->rms_window_idx + 1) % this->rms_window.size();
                double window_max = 0.0;
                for (const auto v : this->rms_window) {
                    if (v > window_max) window_max = v;
                }
                // Hysteresis: exit silence when the loudest frame in the
                // window clears the configured trigger magnitude; re-enter
                // only once the peak drops to a quarter of that level, so
                // transient silence between orchestral phrases does not
                // chatter the gate.
                if (this->in_silence && window_max > this->trigger_magnitude) {
                    this->in_silence = false;
                } else if (!this->in_silence && window_max < 0.25 * this->trigger_magnitude) {
                    this->in_silence = true;
                }

                // function 1: "real audible beat" — gated by the silence detector
                // so phantom beats between tracks or during setup don't leak out.
                if (has_beat && !this->in_silence) {
                    dmxfish::events::event e(dmxfish::events::event_type::SINGLE_TRIGGER,
                                             dmxfish::events::event_sender_t { this->get_sender_id(), 1 });
                    event_storage->insert_event(e);
                }
                this->send_amplitude_update_to_gui(static_cast<long>(window_max));
            }
        } catch (std::runtime_error &e) {
            ::spdlog::error("Failed to use pulse stream: {}", e.what());
        }
        ::spdlog::info("Leaving Pulse audio extraction thread.");
    }

    void audioinput_event_source::send_amplitude_update_to_gui(long value) {
        if (auto iomanager = get_iomanager_instance(); iomanager != nullptr) {
            auto update_message = missiondmx::fish::ipcmessages::update_parameter();
            update_message.set_filter_id("::fish.builtin.audioextract");
            // There will never be a filter id containing :: therefore we can do this.
            update_message.set_parameter_key("current_amplitude");
            update_message.set_scene_id(-1);
            update_message.set_parameter_value(std::to_string(value));
            iomanager->push_msg_to_all_gui(update_message, ::missiondmx::fish::ipcmessages::MSGT_UPDATE_PARAMETER);
        }
    }
}
