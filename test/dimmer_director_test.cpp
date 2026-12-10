#define BOOST_AUTO_TEST_MAIN
#define BOOST_TEST_MODULE FISH_TESTS
#include <boost/test/included/unit_test.hpp>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "filters/filter_dimmer_director.hpp"
#include "lib/logging.hpp"

using namespace dmxfish::filters;

namespace {

struct test_io {
    uint16_t dimmer = 0;
    std::vector<uint16_t> global_mixins;
    std::vector<uint16_t> global_offsets;
    std::vector<uint16_t> group_mixins;
    std::vector<uint16_t> group_offsets;
};

uint16_t read_output(filter_dimmer_director& fil, const std::string& filter_id, const std::string& group_name, uint32_t x, uint32_t y, uint32_t z) {
    channel_mapping map;
    fil.get_output_channels(map, filter_id);
    const auto key = filter_id + ":" + group_name + "_" + std::to_string(x) + "_" + std::to_string(y) + "_" + std::to_string(z);
    return *map.sixteen_bit_channels.at(key);
}

std::string encode_samples(const std::vector<float>& samples) {
    std::string out;
    for (size_t i = 0; i < samples.size(); i++) {
        if (i > 0) {
            out += ",";
        }
        out += std::to_string(samples[i]);
    }
    return out;
}

} // namespace

BOOST_AUTO_TEST_CASE(passthrough_single_cell) {
    spdlog::set_level(spdlog::level::warn);
    filter_dimmer_director fil;

    std::map<std::string, std::string> conf;
    conf["groups"] = "g:1:1:1:0:0:0:0:0";
    conf["effect_curves"] = "e0:REPEAT:0.1:1:1.0";
    conf["dimmer_curves"] = "d0:LIN:";
    std::map<std::string, std::string> init;
    fil.pre_setup(conf, init, "f");

    uint16_t dimmer = 32768; // ~50%
    channel_mapping in;
    in.sixteen_bit_channels["g"] = &dimmer;
    fil.setup_filter(conf, init, in, "f");
    fil.scene_activated();

    fil.update();
    const auto out = read_output(fil, "f", "g", 0, 0, 0);
    BOOST_TEST(std::abs(static_cast<int>(out) - 32768) < 2);
}

BOOST_AUTO_TEST_CASE(global_mixin_halves_output) {
    filter_dimmer_director fil;

    std::map<std::string, std::string> conf;
    conf["groups"] = "g:1:1:1:0:0:0:0:0";
    conf["effect_curves"] = "e0:REPEAT:0.1:1:1.0";
    conf["dimmer_curves"] = "d0:LIN:";
    std::map<std::string, std::string> init;
    fil.pre_setup(conf, init, "f");

    uint16_t dimmer = 60000;
    uint16_t mix = 32768; // ~0.5
    channel_mapping in;
    in.sixteen_bit_channels["g"] = &dimmer;
    in.sixteen_bit_channels["mixin_0"] = &mix;
    fil.setup_filter(conf, init, in, "f");
    fil.scene_activated();

    fil.update();
    const auto out = read_output(fil, "f", "g", 0, 0, 0);
    BOOST_TEST(std::abs(static_cast<int>(out) - 30000) < 100);
}

BOOST_AUTO_TEST_CASE(group_mixin_isolated_to_group) {
    filter_dimmer_director fil;

    std::map<std::string, std::string> conf;
    conf["groups"] = "g1:1:1:1:1:0:0:0:0;g2:1:1:1:0:0:0:0:0";
    conf["effect_curves"] = "e0:REPEAT:0.1:1:1.0";
    conf["dimmer_curves"] = "d0:LIN:";
    std::map<std::string, std::string> init;
    fil.pre_setup(conf, init, "f");

    uint16_t dimmer1 = 60000;
    uint16_t dimmer2 = 60000;
    uint16_t mix = 32768;
    channel_mapping in;
    in.sixteen_bit_channels["g1"] = &dimmer1;
    in.sixteen_bit_channels["g2"] = &dimmer2;
    in.sixteen_bit_channels["mixin_g1_0"] = &mix;
    fil.setup_filter(conf, init, in, "f");
    fil.scene_activated();

    fil.update();
    const auto out1 = read_output(fil, "f", "g1", 0, 0, 0);
    const auto out2 = read_output(fil, "f", "g2", 0, 0, 0);
    BOOST_TEST(std::abs(static_cast<int>(out1) - 30000) < 100);
    BOOST_TEST(std::abs(static_cast<int>(out2) - 60000) < 2);
}

BOOST_AUTO_TEST_CASE(offset_saturates_output) {
    filter_dimmer_director fil;

    std::map<std::string, std::string> conf;
    conf["groups"] = "g:1:1:1:0:0:0:0:0";
    conf["effect_curves"] = "e0:REPEAT:0.1:1:1.0";
    conf["dimmer_curves"] = "d0:LIN:";
    std::map<std::string, std::string> init;
    fil.pre_setup(conf, init, "f");

    uint16_t dimmer = 0;
    uint16_t off = 65535;
    channel_mapping in;
    in.sixteen_bit_channels["g"] = &dimmer;
    in.sixteen_bit_channels["offset_0"] = &off;
    fil.setup_filter(conf, init, in, "f");
    fil.scene_activated();

    fil.update();
    BOOST_TEST(read_output(fil, "f", "g", 0, 0, 0) == 65535);
}

BOOST_AUTO_TEST_CASE(phase_fanout_x_axis) {
    filter_dimmer_director fil;

    std::vector<float> samples = {0.0f, 0.25f, 0.5f, 0.75f};
    std::map<std::string, std::string> conf;
    conf["groups"] = "g:4:1:1:0:0:1:0:0"; // phase_x = 1
    conf["effect_curves"] = "e0:REPEAT:0.1:1:" + encode_samples(samples);
    conf["dimmer_curves"] = "d0:LIN:";
    std::map<std::string, std::string> init;
    fil.pre_setup(conf, init, "f");

    uint16_t dimmer = 65535;
    channel_mapping in;
    in.sixteen_bit_channels["g"] = &dimmer;
    fil.setup_filter(conf, init, in, "f");
    fil.scene_activated();

    fil.update(); // tick=0 during the call; increments afterwards
    for (uint32_t x = 0; x < 4; x++) {
        const auto expected = static_cast<uint16_t>(samples[x] * 65535.0f);
        BOOST_TEST(std::abs(static_cast<int>(read_output(fil, "f", "g", x, 0, 0)) - static_cast<int>(expected)) < 3);
    }
    fil.update(); // tick=1
    for (uint32_t x = 0; x < 4; x++) {
        const auto expected = static_cast<uint16_t>(samples[(1 + x) % 4] * 65535.0f);
        BOOST_TEST(std::abs(static_cast<int>(read_output(fil, "f", "g", x, 0, 0)) - static_cast<int>(expected)) < 3);
    }
}

BOOST_AUTO_TEST_CASE(repeat_mode_wraps) {
    filter_dimmer_director fil;

    std::vector<float> samples = {1.0f, 0.5f};
    std::map<std::string, std::string> conf;
    conf["groups"] = "g:1:1:1:0:0:0:0:0";
    conf["effect_curves"] = "e0:REPEAT:0.1:1:" + encode_samples(samples);
    conf["dimmer_curves"] = "d0:LIN:";
    std::map<std::string, std::string> init;
    fil.pre_setup(conf, init, "f");

    uint16_t dimmer = 65535;
    channel_mapping in;
    in.sixteen_bit_channels["g"] = &dimmer;
    fil.setup_filter(conf, init, in, "f");
    fil.scene_activated();

    fil.update(); // tick 0
    BOOST_TEST(read_output(fil, "f", "g", 0, 0, 0) == 65535);
    fil.update(); // tick 1
    BOOST_TEST(std::abs(static_cast<int>(read_output(fil, "f", "g", 0, 0, 0)) - 32768) < 3);
    fil.update(); // tick 2 wraps
    BOOST_TEST(read_output(fil, "f", "g", 0, 0, 0) == 65535);
}

BOOST_AUTO_TEST_CASE(trigger_mode_starts_on_delta) {
    filter_dimmer_director fil;

    std::vector<float> samples = {0.2f, 0.4f, 0.6f, 0.8f, 1.0f};
    std::map<std::string, std::string> conf;
    conf["groups"] = "g:1:1:1:0:0:0:0:0";
    conf["effect_curves"] = "e0:TRIGGER:0.1:1:" + encode_samples(samples);
    conf["dimmer_curves"] = "d0:LIN:";
    std::map<std::string, std::string> init;
    fil.pre_setup(conf, init, "f");

    uint16_t dimmer = 0;
    channel_mapping in;
    in.sixteen_bit_channels["g"] = &dimmer;
    fil.setup_filter(conf, init, in, "f");
    fil.scene_activated();

    // Settle at 0 so no trigger
    fil.update();
    BOOST_TEST(read_output(fil, "f", "g", 0, 0, 0) == 0); // f0 == 0 -> output 0

    // Step input up — delta > 0.1 threshold
    dimmer = 65535;
    fil.update();
    const auto t0_out = read_output(fil, "f", "g", 0, 0, 0);
    BOOST_TEST(std::abs(static_cast<int>(t0_out) - static_cast<int>(samples[0] * 65535.0f)) < 10);

    fil.update();
    const auto t1_out = read_output(fil, "f", "g", 0, 0, 0);
    BOOST_TEST(std::abs(static_cast<int>(t1_out) - static_cast<int>(samples[1] * 65535.0f)) < 10);
}

BOOST_AUTO_TEST_CASE(dimmer_curve_lin_identity) {
    filter_dimmer_director fil;

    std::map<std::string, std::string> conf;
    conf["groups"] = "g:1:1:1:0:0:0:0:0";
    conf["effect_curves"] = "e0:REPEAT:0.1:1:1.0";
    conf["dimmer_curves"] = "d0:LIN:";
    std::map<std::string, std::string> init;
    fil.pre_setup(conf, init, "f");

    uint16_t dimmer = 16384; // 25%
    channel_mapping in;
    in.sixteen_bit_channels["g"] = &dimmer;
    fil.setup_filter(conf, init, in, "f");
    fil.scene_activated();

    fil.update();
    BOOST_TEST(std::abs(static_cast<int>(read_output(fil, "f", "g", 0, 0, 0)) - 16384) < 2);
}

BOOST_AUTO_TEST_CASE(dimmer_curve_lin_scaled) {
    // f(x) = 0.5*x + 0 — slope only.
    filter_dimmer_director fil;

    std::map<std::string, std::string> conf;
    conf["groups"] = "g:1:1:1:0:0:0:0:0";
    conf["effect_curves"] = "e0:REPEAT:0.1:1:1.0";
    conf["dimmer_curves"] = "d0:LIN:0.5,0";
    std::map<std::string, std::string> init;
    fil.pre_setup(conf, init, "f");

    uint16_t dimmer = 65535; // f0 == 1
    channel_mapping in;
    in.sixteen_bit_channels["g"] = &dimmer;
    fil.setup_filter(conf, init, in, "f");
    fil.scene_activated();

    fil.update();
    BOOST_TEST(std::abs(static_cast<int>(read_output(fil, "f", "g", 0, 0, 0)) - 32768) < 3);
}

BOOST_AUTO_TEST_CASE(dimmer_curve_lin_offset) {
    // f(x) = 0.5*x + 0.25 — slope + bias.
    filter_dimmer_director fil;

    std::map<std::string, std::string> conf;
    conf["groups"] = "g:1:1:1:0:0:0:0:0";
    conf["effect_curves"] = "e0:REPEAT:0.1:1:1.0";
    conf["dimmer_curves"] = "d0:LIN:0.5,0.25";
    std::map<std::string, std::string> init;
    fil.pre_setup(conf, init, "f");

    uint16_t dimmer = 32768; // f0 ~ 0.5
    channel_mapping in;
    in.sixteen_bit_channels["g"] = &dimmer;
    fil.setup_filter(conf, init, in, "f");
    fil.scene_activated();

    fil.update();
    // Pre-dimmer-curve f ~ 0.5. After LIN(0.5, 0.25): 0.5 * 0.5 + 0.25 = 0.5 -> ~32768.
    BOOST_TEST(std::abs(static_cast<int>(read_output(fil, "f", "g", 0, 0, 0)) - 32768) < 100);
}

BOOST_AUTO_TEST_CASE(dimmer_curve_lin_clamps_at_bounds) {
    // f(x) = 2*x + 0.5 overshoots at x >= 0.25; must saturate to 1.0 (65535).
    // f(x) = 2*x - 0.5 undershoots at x <= 0.25; must saturate to 0.
    filter_dimmer_director fil;

    std::map<std::string, std::string> conf;
    conf["groups"] = "g:1:1:1:0:0:0:0:0";
    conf["effect_curves"] = "e0:REPEAT:0.1:1:1.0";
    conf["dimmer_curves"] = "high:LIN:2,0.5;low:LIN:2,-0.5";
    std::map<std::string, std::string> init;
    fil.pre_setup(conf, init, "f");

    uint16_t dimmer = 32768; // f0 ~ 0.5
    channel_mapping in;
    in.sixteen_bit_channels["g"] = &dimmer;
    fil.setup_filter(conf, init, in, "f");
    fil.scene_activated();

    // Default dimmer curve 0 (high): 2 * 0.5 + 0.5 = 1.5 -> clamped to 1.0 -> 65535.
    fil.update();
    BOOST_TEST(read_output(fil, "f", "g", 0, 0, 0) == 65535);

    // Switch to low: 2 * 0.5 - 0.5 = 0.5 -> stays mid-scale.
    BOOST_TEST(fil.receive_update_from_gui("active_dimmer", "g:1") == true);
    fil.update();
    BOOST_TEST(std::abs(static_cast<int>(read_output(fil, "f", "g", 0, 0, 0)) - 32768) < 100);

    // Drop the dimmer so f0 ~ 0.1: 2 * 0.1 - 0.5 = -0.3 -> clamped to 0.
    dimmer = 6554;
    fil.update();
    BOOST_TEST(read_output(fil, "f", "g", 0, 0, 0) == 0);
}

BOOST_AUTO_TEST_CASE(effect_curve_rejects_oversized_window) {
    filter_dimmer_director fil;

    std::map<std::string, std::string> conf;
    conf["groups"] = "g:1:1:1:0:0:0:0:0";
    // 65536 is one over the 65535 cap.
    conf["effect_curves"] = "e0:TRIGGER:0.1:65536:1.0";
    conf["dimmer_curves"] = "d0:LIN:";
    std::map<std::string, std::string> init;
    BOOST_CHECK_THROW(fil.pre_setup(conf, init, "f"), filter_config_exception);
}

BOOST_AUTO_TEST_CASE(trigger_mixed_windows_use_largest) {
    // Two TRIGGER curves with different window sizes; starting with the smaller-window
    // curve and switching to the larger one at runtime must not read past the ring
    // buffer, i.e. max_window must be sized to the largest observed window.
    filter_dimmer_director fil;

    std::map<std::string, std::string> conf;
    conf["groups"] = "g:1:1:1:0:0:0:0:0";
    conf["effect_curves"] =
        "small:TRIGGER:0.1:1:0.5,0.5;"
        "large:TRIGGER:0.1:8:1.0,1.0,1.0,1.0,1.0,1.0,1.0,1.0";
    conf["dimmer_curves"] = "d0:LIN:";
    std::map<std::string, std::string> init;
    fil.pre_setup(conf, init, "f");

    uint16_t dimmer = 0;
    channel_mapping in;
    in.sixteen_bit_channels["g"] = &dimmer;
    fil.setup_filter(conf, init, in, "f");
    fil.scene_activated();

    for (int i = 0; i < 4; i++) fil.update();
    BOOST_TEST(fil.receive_update_from_gui("active_effect", "g:1") == true);
    dimmer = 65535;
    for (int i = 0; i < 20; i++) fil.update();
    BOOST_TEST(read_output(fil, "f", "g", 0, 0, 0) == 65535);
}

BOOST_AUTO_TEST_CASE(dimmer_curve_lin_rejects_malformed_params) {
    filter_dimmer_director fil;

    std::map<std::string, std::string> conf;
    conf["groups"] = "g:1:1:1:0:0:0:0:0";
    conf["effect_curves"] = "e0:REPEAT:0.1:1:1.0";
    conf["dimmer_curves"] = "d0:LIN:1.0";  // Only one parameter — must be rejected.
    std::map<std::string, std::string> init;
    BOOST_CHECK_THROW(fil.pre_setup(conf, init, "f"), filter_config_exception);
}

BOOST_AUTO_TEST_CASE(dimmer_curve_sig_midpoint) {
    filter_dimmer_director fil;

    std::map<std::string, std::string> conf;
    conf["groups"] = "g:1:1:1:0:0:0:0:0";
    conf["effect_curves"] = "e0:REPEAT:0.1:1:1.0";
    conf["dimmer_curves"] = "d0:SIG:";
    std::map<std::string, std::string> init;
    fil.pre_setup(conf, init, "f");

    uint16_t dimmer = 32768; // ~50%
    channel_mapping in;
    in.sixteen_bit_channels["g"] = &dimmer;
    fil.setup_filter(conf, init, in, "f");
    fil.scene_activated();

    fil.update();
    // SIG(0.5) = 0.5 — stays near the midpoint
    BOOST_TEST(std::abs(static_cast<int>(read_output(fil, "f", "g", 0, 0, 0)) - 32768) < 200);
}

BOOST_AUTO_TEST_CASE(dimmer_curve_bezier_linear_control_points) {
    filter_dimmer_director fil;

    std::map<std::string, std::string> conf;
    conf["groups"] = "g:1:1:1:0:0:0:0:0";
    conf["effect_curves"] = "e0:REPEAT:0.1:1:1.0";
    conf["dimmer_curves"] = "d0:BEZIER:0,0.3333,0.6667,1";
    std::map<std::string, std::string> init;
    fil.pre_setup(conf, init, "f");

    uint16_t dimmer = 32768;
    channel_mapping in;
    in.sixteen_bit_channels["g"] = &dimmer;
    fil.setup_filter(conf, init, in, "f");
    fil.scene_activated();

    fil.update();
    BOOST_TEST(std::abs(static_cast<int>(read_output(fil, "f", "g", 0, 0, 0)) - 32768) < 200);
}

BOOST_AUTO_TEST_CASE(runtime_switch_active_effect) {
    filter_dimmer_director fil;

    std::map<std::string, std::string> conf;
    conf["groups"] = "g:1:1:1:0:0:0:0:0";
    conf["effect_curves"] = "e0:REPEAT:0.1:1:1.0;e1:REPEAT:0.1:1:0.5";
    conf["dimmer_curves"] = "d0:LIN:";
    std::map<std::string, std::string> init;
    fil.pre_setup(conf, init, "f");

    uint16_t dimmer = 65535;
    channel_mapping in;
    in.sixteen_bit_channels["g"] = &dimmer;
    fil.setup_filter(conf, init, in, "f");
    fil.scene_activated();

    fil.update();
    BOOST_TEST(read_output(fil, "f", "g", 0, 0, 0) == 65535);

    BOOST_TEST(fil.receive_update_from_gui("active_effect", "g:1") == true);
    fil.update();
    BOOST_TEST(std::abs(static_cast<int>(read_output(fil, "f", "g", 0, 0, 0)) - 32768) < 3);

    BOOST_TEST(fil.receive_update_from_gui("active_effect", "g:5") == false);
    BOOST_TEST(fil.receive_update_from_gui("active_effect", "nonexistent:0") == false);
    BOOST_TEST(fil.receive_update_from_gui("unknown_key", "g:0") == false);
}

BOOST_AUTO_TEST_CASE(pause_resume_repeat_curve) {
    filter_dimmer_director fil;

    // 4-sample sawtooth. With dimmer=65535 and LIN, each tick produces one of these samples directly.
    std::vector<float> samples = {0.0f, 0.25f, 0.5f, 0.75f};
    std::map<std::string, std::string> conf;
    conf["groups"] = "g:1:1:1:0:0:0:0:0";
    conf["effect_curves"] = "e0:REPEAT:0.1:1:" + encode_samples(samples);
    conf["dimmer_curves"] = "d0:LIN:";
    std::map<std::string, std::string> init;
    fil.pre_setup(conf, init, "f");

    uint16_t dimmer = 65535;
    channel_mapping in;
    in.sixteen_bit_channels["g"] = &dimmer;
    fil.setup_filter(conf, init, in, "f");
    fil.scene_activated();

    fil.update(); // tick 0 -> sample 0 -> 0
    BOOST_TEST(read_output(fil, "f", "g", 0, 0, 0) == 0);
    fil.update(); // tick 1 -> sample 1 -> ~16384
    BOOST_TEST(std::abs(static_cast<int>(read_output(fil, "f", "g", 0, 0, 0)) - 16384) < 3);

    // Pause: subsequent updates must freeze the output at the current sample index.
    BOOST_TEST(fil.receive_update_from_gui("pause_effect", "g") == true);
    const auto frozen = read_output(fil, "f", "g", 0, 0, 0);
    for (int i = 0; i < 10; i++) {
        fil.update();
        BOOST_TEST(read_output(fil, "f", "g", 0, 0, 0) == frozen);
    }

    // Pausing an already-paused group fails.
    BOOST_TEST(fil.receive_update_from_gui("pause_effect", "g") == false);

    // Resume: index continues from where it left off, not from the current wall-clock tick.
    BOOST_TEST(fil.receive_update_from_gui("resume_effect", "g") == true);
    fil.update(); // continues the sawtooth: next sample after sample 1 is sample 2
    BOOST_TEST(std::abs(static_cast<int>(read_output(fil, "f", "g", 0, 0, 0)) - 32768) < 3);
    fil.update(); // sample 3
    BOOST_TEST(std::abs(static_cast<int>(read_output(fil, "f", "g", 0, 0, 0)) - 49152) < 3);
}

BOOST_AUTO_TEST_CASE(pause_rejected_for_trigger_curve) {
    filter_dimmer_director fil;

    std::map<std::string, std::string> conf;
    conf["groups"] = "g:1:1:1:0:0:0:0:0";
    conf["effect_curves"] = "e0:TRIGGER:0.1:1:1.0,1.0,1.0";
    conf["dimmer_curves"] = "d0:LIN:";
    std::map<std::string, std::string> init;
    fil.pre_setup(conf, init, "f");

    uint16_t dimmer = 32768;
    channel_mapping in;
    in.sixteen_bit_channels["g"] = &dimmer;
    fil.setup_filter(conf, init, in, "f");
    fil.scene_activated();
    fil.update();

    BOOST_TEST(fil.receive_update_from_gui("pause_effect", "g") == false);
}

BOOST_AUTO_TEST_CASE(resume_is_noop_when_not_paused) {
    filter_dimmer_director fil;

    std::map<std::string, std::string> conf;
    conf["groups"] = "g:1:1:1:0:0:0:0:0";
    conf["effect_curves"] = "e0:REPEAT:0.1:1:0.5";
    conf["dimmer_curves"] = "d0:LIN:";
    std::map<std::string, std::string> init;
    fil.pre_setup(conf, init, "f");

    uint16_t dimmer = 65535;
    channel_mapping in;
    in.sixteen_bit_channels["g"] = &dimmer;
    fil.setup_filter(conf, init, in, "f");
    fil.scene_activated();

    // No-op resume on a never-paused group is a successful no-op.
    BOOST_TEST(fil.receive_update_from_gui("resume_effect", "g") == true);
    // Unknown group fails for both operations.
    BOOST_TEST(fil.receive_update_from_gui("resume_effect", "ghost") == false);
    BOOST_TEST(fil.receive_update_from_gui("pause_effect", "ghost") == false);
}

BOOST_AUTO_TEST_CASE(switching_active_effect_resumes_playback) {
    filter_dimmer_director fil;

    std::map<std::string, std::string> conf;
    conf["groups"] = "g:1:1:1:0:0:0:0:0";
    conf["effect_curves"] = "e0:REPEAT:0.1:1:1.0,1.0;e1:REPEAT:0.1:1:0.5,0.5";
    conf["dimmer_curves"] = "d0:LIN:";
    std::map<std::string, std::string> init;
    fil.pre_setup(conf, init, "f");

    uint16_t dimmer = 65535;
    channel_mapping in;
    in.sixteen_bit_channels["g"] = &dimmer;
    fil.setup_filter(conf, init, in, "f");
    fil.scene_activated();

    fil.update();
    BOOST_TEST(fil.receive_update_from_gui("pause_effect", "g") == true);
    // Switching the active effect clears pause state, so a subsequent pause is accepted again.
    BOOST_TEST(fil.receive_update_from_gui("active_effect", "g:1") == true);
    BOOST_TEST(fil.receive_update_from_gui("pause_effect", "g") == true);
}

BOOST_AUTO_TEST_CASE(performance_five_groups_fifty_cubed) {
    // Acceptance test: 5 groups each 50x50x50 (625 000 cells) must average no more than 3 ms per update() call.
    filter_dimmer_director fil;

    std::vector<float> samples(128);
    for (size_t i = 0; i < samples.size(); i++) {
        samples[i] = std::sin(2.0f * 3.14159265f * static_cast<float>(i) / static_cast<float>(samples.size()));
    }
    std::map<std::string, std::string> conf;
    conf["groups"] = "g0:50:50:50:0:0:1:1:1;g1:50:50:50:0:0:2:1:3;g2:50:50:50:0:0:1:3:1;g3:50:50:50:0:0:1:1:1;g4:50:50:50:0:0:5:1:1";
    conf["effect_curves"] = "wave:REPEAT:0.1:1:" + encode_samples(samples);
    conf["dimmer_curves"] = "d0:LIN:";
    std::map<std::string, std::string> init;
    fil.pre_setup(conf, init, "f");

    uint16_t d0 = 20000, d1 = 25000, d2 = 30000, d3 = 35000, d4 = 40000;
    uint16_t mix = 32768;
    uint16_t off = 1000;
    channel_mapping in;
    in.sixteen_bit_channels["g0"] = &d0;
    in.sixteen_bit_channels["g1"] = &d1;
    in.sixteen_bit_channels["g2"] = &d2;
    in.sixteen_bit_channels["g3"] = &d3;
    in.sixteen_bit_channels["g4"] = &d4;
    in.sixteen_bit_channels["mixin_0"] = &mix;
    in.sixteen_bit_channels["offset_0"] = &off;
    fil.setup_filter(conf, init, in, "f");
    fil.scene_activated();

    constexpr int warmup = 10;
    constexpr int measured = 100;
    for (int i = 0; i < warmup; i++) {
        fil.update();
    }

    const auto t_start = std::chrono::steady_clock::now();
    for (int i = 0; i < measured; i++) {
        fil.update();
    }
    const auto t_end = std::chrono::steady_clock::now();

    const auto total_us = std::chrono::duration_cast<std::chrono::microseconds>(t_end - t_start).count();
    const double mean_ms = static_cast<double>(total_us) / 1000.0 / static_cast<double>(measured);
    spdlog::info("dimmer_director 5x50^3 mean update time: {:.3f} ms", mean_ms);
    BOOST_TEST(mean_ms <= 3.0);
}

BOOST_AUTO_TEST_CASE(performance_trigger_mode) {
    // TRIGGER-mode perf probe. Uses a moderate window_size so the per-cell ring buffer
    // stays memory-realistic under the current layout while still exercising the hot path.
    filter_dimmer_director fil;

    std::vector<float> samples(128);
    for (size_t i = 0; i < samples.size(); i++) {
        samples[i] = static_cast<float>(i) / static_cast<float>(samples.size() - 1);
    }
    std::map<std::string, std::string> conf;
    conf["groups"] = "g0:50:50:50:0:0:1:1:1;g1:50:50:50:0:0:2:1:3;g2:50:50:50:0:0:1:3:1;g3:50:50:50:0:0:1:1:1;g4:50:50:50:0:0:5:1:1";
    conf["effect_curves"] = "pulse:TRIGGER:0.05:32:" + encode_samples(samples);
    conf["dimmer_curves"] = "d0:LIN:";
    std::map<std::string, std::string> init;
    fil.pre_setup(conf, init, "f");

    uint16_t d0 = 10000, d1 = 10000, d2 = 10000, d3 = 10000, d4 = 10000;
    channel_mapping in;
    in.sixteen_bit_channels["g0"] = &d0;
    in.sixteen_bit_channels["g1"] = &d1;
    in.sixteen_bit_channels["g2"] = &d2;
    in.sixteen_bit_channels["g3"] = &d3;
    in.sixteen_bit_channels["g4"] = &d4;
    fil.setup_filter(conf, init, in, "f");
    fil.scene_activated();

    constexpr int warmup = 10;
    constexpr int measured = 100;
    for (int i = 0; i < warmup; i++) {
        // Oscillate the input so triggers fire periodically.
        d0 = d1 = d2 = d3 = d4 = static_cast<uint16_t>((i % 2) ? 60000 : 5000);
        fil.update();
    }

    const auto t_start = std::chrono::steady_clock::now();
    for (int i = 0; i < measured; i++) {
        d0 = d1 = d2 = d3 = d4 = static_cast<uint16_t>((i % 2) ? 60000 : 5000);
        fil.update();
    }
    const auto t_end = std::chrono::steady_clock::now();

    const auto total_us = std::chrono::duration_cast<std::chrono::microseconds>(t_end - t_start).count();
    const double mean_ms = static_cast<double>(total_us) / 1000.0 / static_cast<double>(measured);
    spdlog::info("dimmer_director TRIGGER 5x50^3 mean update time: {:.3f} ms", mean_ms);
    // No hard assertion — this is a measurement probe.
}
