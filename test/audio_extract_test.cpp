//
// Created by doralitze on 5/13/25.
// SPDX-License-Identifier: GPL-3.0-or-later
//

#define BOOST_AUTO_TEST_MAIN
#define BOOST_TEST_MODULE FISH_TESTS
#include <boost/test/included/unit_test.hpp>

#include <chrono>
#include <cstdlib>
#include <thread>

#include "events/event.hpp"
#include "sound/audioinput_event_source.hpp"
#include "sound/fft.hpp"

#include "main.hpp"

#include "../test/iomanager_test_fixture.hpp"

struct audio_gf {
    /*
     * For debugging purposes: pactl load-module module-loopback routes micorphone input to the speakers
     */
    audio_gf() {
        dmxfish::audio::train_fft(true);
        ::spdlog::info("Creating virtual microphone");
        system("pactl load-module module-pipe-source source_name=virtmic file=/tmp/virtmic_test format=s16le rate=44100 channels=2");
    }
    ~audio_gf() {
        ::spdlog::info("Destroying virtual microphone");
        system("pactl unload-module module-pipe-source");
    }
};

BOOST_TEST_GLOBAL_FIXTURE(audio_gf);

BOOST_AUTO_TEST_CASE(event_count_test) {
    using namespace dmxfish::events;
    auto storage_ptr = get_event_storage_instance();
    auto s_ptr = event_source::create<dmxfish::audio::audioinput_event_source>(storage_ptr, "test-audio-extract-source");
    auto msg = s_ptr->encode_proto_message();
    std::cout << "loading conf" << std::endl;
    auto conf = msg.mutable_configuration();
    conf->operator[]("dev") = "virtmic";
    std::cout << "Received configuration:" << std::endl;
    for (auto& [k, v] : *conf) {
        std::cout << k << "=" << v << std::endl;
    }
    std::cout << "Writing conf" << std::endl;
    s_ptr->update_conf_from_message(msg);
    std::cout << "Playing test file" << std::endl;
    // Rate-limit the writer to the pipe source's declared byte rate (44100 Hz x 2 ch x 2 bytes
    // = 176400 B/s). Without this, the writer dumps the whole 31 MB WAV as fast as the kernel
    // pipe and PulseAudio can accept it; the recorder then processes thousands of frames per
    // second, pushing BTrack far past its beat period and producing phantom beats.
    std::thread t([]() {system("timeout 30 sh -c 'pv -q -L 176400 submodules/resources/testdata/test_extract_music_features.wav > /tmp/virtmic_test'");});
    using namespace std::chrono_literals;
    std::this_thread::sleep_for(20000ms);
    conf->operator[]("dev") = "";
    s_ptr->update_conf_from_message(msg);
    storage_ptr->swap_buffers();
    size_t count = 0;
    for (const auto& e : storage_ptr->get_storage()) {
        if (e.get_event_sender().decoded_representation.sender == s_ptr->get_sender_id()) {
            count++;
        }
    }
    std::cout << "\nCollected " << count << " beats." << std::endl;
    s_ptr = nullptr;
    t.join();
    BOOST_CHECK(count > 10);
    BOOST_CHECK(count < 60);
}

BOOST_AUTO_TEST_CASE(waltz_beat_and_silence_test) {
    using namespace dmxfish::events;
    using namespace std::chrono_literals;

    // Fixture: 40 s of ~107 BPM waltz (from archive.org pcast329,
    // "Waltzes for Orchestra") followed by 8 s of pure digital silence.
    // See test_waltz_features.wav in the resources submodule.
    constexpr double expected_bpm = 107.0;
    constexpr int music_seconds = 40;
    // The silence detector has ~1 s of look-back plus BTrack's own tempo
    // lock inertia; split the 8 s tail into a 2 s transition grace
    // period (events ignored) and a 6 s steady-silence window (events
    // must be strictly zero).
    constexpr int silence_transition_seconds = 2;
    constexpr int steady_silence_seconds = 6;
    const double expected_music_beats = expected_bpm / 60.0 * music_seconds;

    auto storage_ptr = get_event_storage_instance();
    auto s_ptr = event_source::create<dmxfish::audio::audioinput_event_source>(
        storage_ptr, "test-waltz-extract-source");
    auto msg = s_ptr->encode_proto_message();
    auto conf = msg.mutable_configuration();
    conf->operator[]("dev") = "virtmic";
    s_ptr->update_conf_from_message(msg);

    // ffmpeg -re plays at native rate, so no external rate limiter (pv/sox) needed.
    std::thread t([]() {
        system("timeout 60 ffmpeg -nostdin -hide_banner -loglevel error -re "
               "-i submodules/resources/testdata/test_waltz_features.wav "
               "-f s16le -ar 44100 -ac 2 - > /tmp/virtmic_test");
    });

    const auto count_events = [&](uint32_t sender_function) {
        size_t n = 0;
        for (const auto& e : storage_ptr->get_storage()) {
            const auto& sid = e.get_event_sender().decoded_representation;
            if (sid.sender == s_ptr->get_sender_id() && sid.sender_function == sender_function) {
                ++n;
            }
        }
        return n;
    };

    // Music phase.
    std::this_thread::sleep_for(std::chrono::seconds(music_seconds));
    storage_ptr->swap_buffers();
    const size_t music_func0 = count_events(0);
    const size_t music_func1 = count_events(1);
    std::cout << "\nMusic phase: function 0 = " << music_func0
              << ", function 1 = " << music_func1
              << " (expected ~" << expected_music_beats << ")" << std::endl;

    // Transition grace period — swap and discard, letting the silence
    // detector converge on the fixture's silent tail.
    std::this_thread::sleep_for(std::chrono::seconds(silence_transition_seconds));
    storage_ptr->swap_buffers();
    (void) count_events(0);
    (void) count_events(1);

    // Steady silence phase.
    std::this_thread::sleep_for(std::chrono::seconds(steady_silence_seconds));
    storage_ptr->swap_buffers();
    const size_t silence_func0 = count_events(0);
    const size_t silence_func1 = count_events(1);
    std::cout << "Steady silence phase: function 0 = " << silence_func0
              << ", function 1 = " << silence_func1 << std::endl;

    conf->operator[]("dev") = "";
    s_ptr->update_conf_from_message(msg);
    s_ptr = nullptr;
    t.join();

    // Music phase: function 1 (silence-gated real beats) should match tempo
    // within +/-15%. Includes slack for BTrack's lock-in and the silence
    // detector's look-back at the music start.
    BOOST_CHECK(music_func1 > expected_music_beats * 0.85);
    BOOST_CHECK(music_func1 < expected_music_beats * 1.15);

    // Steady silence: function 1 must be exactly zero. No audible beat
    // means no event — that is the whole point of the production fix.
    BOOST_CHECK_EQUAL(silence_func1, 0u);

    // Function 0 is the free-running metronome; it must keep ticking through
    // the silent tail. If this ever drops to zero a future change has
    // accidentally gated function 0 too.
    BOOST_CHECK(silence_func0 > 0);
}

// TODO write test case for event count filter
