#define BOOST_AUTO_TEST_MAIN
#define BOOST_TEST_MODULE FISH_TESTS
#include <boost/test/included/unit_test.hpp>

#include <cmath>

#include "filters/filter_math.hpp"
#include "filters/filter_trigonometric.hpp"
#include "lib/logging.hpp"

using namespace dmxfish::filters;

namespace {

constexpr double TOL = 1e-9;

bool close(double a, double b, double tol = TOL) {
    return std::abs(a - b) <= tol + tol * std::max(std::abs(a), std::abs(b));
}

template <typename FilterT>
double* setup_single(FilterT& fil, double* value_in) {
    channel_mapping input_channels = channel_mapping();
    input_channels.float_channels["value_in"] = value_in;
    std::map<std::string, std::string> cfg;
    std::map<std::string, std::string> params;
    fil.setup_filter(cfg, params, input_channels, "");

    channel_mapping out_map = channel_mapping();
    fil.get_output_channels(out_map, "t");
    return out_map.float_channels.at("t:value");
}

template <typename FilterT>
double* setup_trig(FilterT& fil,
                   double* value_in,
                   double* factor_outer,
                   double* factor_inner,
                   double* phase,
                   double* offset) {
    channel_mapping input_channels = channel_mapping();
    input_channels.float_channels["value_in"] = value_in;
    input_channels.float_channels["factor_outer"] = factor_outer;
    input_channels.float_channels["factor_inner"] = factor_inner;
    input_channels.float_channels["phase"] = phase;
    input_channels.float_channels["offset"] = offset;
    std::map<std::string, std::string> cfg;
    std::map<std::string, std::string> params;
    fil.setup_filter(cfg, params, input_channels, "");

    channel_mapping out_map = channel_mapping();
    fil.get_output_channels(out_map, "t");
    return out_map.float_channels.at("t:value");
}

template <typename FilterT>
double* setup_square(FilterT& fil,
                     double* value_in,
                     double* factor_outer,
                     double* factor_inner,
                     double* phase,
                     double* offset,
                     double* length) {
    channel_mapping input_channels = channel_mapping();
    input_channels.float_channels["value_in"] = value_in;
    input_channels.float_channels["factor_outer"] = factor_outer;
    input_channels.float_channels["factor_inner"] = factor_inner;
    input_channels.float_channels["phase"] = phase;
    input_channels.float_channels["offset"] = offset;
    input_channels.float_channels["length"] = length;
    std::map<std::string, std::string> cfg;
    std::map<std::string, std::string> params;
    fil.setup_filter(cfg, params, input_channels, "");

    channel_mapping out_map = channel_mapping();
    fil.get_output_channels(out_map, "t");
    return out_map.float_channels.at("t:value");
}

}

BOOST_AUTO_TEST_CASE(test_filter_arcsine) {
    spdlog::set_level(spdlog::level::debug);
    filter_arcsine fil = filter_arcsine();
    double in = 0.0;
    const double* out = setup_single(fil, &in);

    for (double v : {-1.0, -0.5, 0.0, 0.5, 1.0}) {
        in = v;
        fil.update();
        const double expected = std::asin(v) * 180.0 / M_PI;
        BOOST_TEST(close(*out, expected),
                   "filter_arcsine(" + std::to_string(v) + ") expected " +
                       std::to_string(expected) + " got " + std::to_string(*out));
    }
}

BOOST_AUTO_TEST_CASE(test_filter_arccosine) {
    spdlog::set_level(spdlog::level::debug);
    filter_arccosine fil = filter_arccosine();
    double in = 0.0;
    const double* out = setup_single(fil, &in);

    for (double v : {-1.0, -0.5, 0.0, 0.5, 1.0}) {
        in = v;
        fil.update();
        const double expected = std::acos(v) * 180.0 / M_PI;
        BOOST_TEST(close(*out, expected),
                   "filter_arccosine(" + std::to_string(v) + ") expected " +
                       std::to_string(expected) + " got " + std::to_string(*out));
    }
}

BOOST_AUTO_TEST_CASE(test_filter_arctangent) {
    spdlog::set_level(spdlog::level::debug);
    filter_arctangent fil = filter_arctangent();
    double in = 0.0;
    const double* out = setup_single(fil, &in);

    for (double v : {-10.0, -1.0, 0.0, 1.0, 10.0}) {
        in = v;
        fil.update();
        const double expected = std::atan(v) * 180.0 / M_PI;
        BOOST_TEST(close(*out, expected),
                   "filter_arctangent(" + std::to_string(v) + ") expected " +
                       std::to_string(expected) + " got " + std::to_string(*out));
    }
}

BOOST_AUTO_TEST_CASE(test_filter_logarithm) {
    spdlog::set_level(spdlog::level::debug);
    filter_logarithm fil = filter_logarithm();
    double in = 1.0;
    const double* out = setup_single(fil, &in);

    for (double v : {0.1, 1.0, 2.0, M_E, 10.0}) {
        in = v;
        fil.update();
        const double expected = std::log(v);
        BOOST_TEST(close(*out, expected),
                   "filter_logarithm(" + std::to_string(v) + ") expected " +
                       std::to_string(expected) + " got " + std::to_string(*out));
    }
}

BOOST_AUTO_TEST_CASE(test_filter_exponential) {
    spdlog::set_level(spdlog::level::debug);
    filter_exponential fil = filter_exponential();
    double in = 0.0;
    const double* out = setup_single(fil, &in);

    for (double v : {-2.0, -1.0, 0.0, 1.0, 2.0}) {
        in = v;
        fil.update();
        const double expected = std::exp(v);
        BOOST_TEST(close(*out, expected),
                   "filter_exponential(" + std::to_string(v) + ") expected " +
                       std::to_string(expected) + " got " + std::to_string(*out));
    }
}

BOOST_AUTO_TEST_CASE(test_filter_sine) {
    spdlog::set_level(spdlog::level::debug);
    filter_sine fil = filter_sine();
    double in = 0.0;
    double factor_outer = 1.0;
    double factor_inner = 1.0;
    double phase = 0.0;
    double offset = 0.0;
    const double* out = setup_trig(fil, &in, &factor_outer, &factor_inner, &phase, &offset);

    for (double v : {0.0, 30.0, 90.0, 180.0, 270.0, 360.0}) {
        in = v;
        fil.update();
        const double expected = sin_deg(v, factor_outer, factor_inner, phase, offset);
        BOOST_TEST(close(*out, expected),
                   "filter_sine(" + std::to_string(v) + ") expected " +
                       std::to_string(expected) + " got " + std::to_string(*out));
    }

    factor_outer = 2.0;
    factor_inner = 0.5;
    phase = 45.0;
    offset = 1.5;
    in = 60.0;
    fil.update();
    const double expected = sin_deg(in, factor_outer, factor_inner, phase, offset);
    BOOST_TEST(close(*out, expected),
               "filter_sine parameterised expected " + std::to_string(expected) +
                   " got " + std::to_string(*out));
}

BOOST_AUTO_TEST_CASE(test_filter_cosine) {
    spdlog::set_level(spdlog::level::debug);
    filter_cosine fil = filter_cosine();
    double in = 0.0;
    double factor_outer = 1.0;
    double factor_inner = 1.0;
    double phase = 0.0;
    double offset = 0.0;
    const double* out = setup_trig(fil, &in, &factor_outer, &factor_inner, &phase, &offset);

    for (double v : {0.0, 30.0, 90.0, 180.0, 270.0, 360.0}) {
        in = v;
        fil.update();
        const double expected = cos_deg(v, factor_outer, factor_inner, phase, offset);
        BOOST_TEST(close(*out, expected),
                   "filter_cosine(" + std::to_string(v) + ") expected " +
                       std::to_string(expected) + " got " + std::to_string(*out));
    }

    factor_outer = 2.0;
    factor_inner = 0.5;
    phase = 45.0;
    offset = 1.5;
    in = 60.0;
    fil.update();
    const double expected = cos_deg(in, factor_outer, factor_inner, phase, offset);
    BOOST_TEST(close(*out, expected),
               "filter_cosine parameterised expected " + std::to_string(expected) +
                   " got " + std::to_string(*out));
}

BOOST_AUTO_TEST_CASE(test_filter_tangent) {
    spdlog::set_level(spdlog::level::debug);
    filter_tangent fil = filter_tangent();
    double in = 0.0;
    double factor_outer = 1.0;
    double factor_inner = 1.0;
    double phase = 0.0;
    double offset = 0.0;
    const double* out = setup_trig(fil, &in, &factor_outer, &factor_inner, &phase, &offset);

    for (double v : {0.0, 30.0, 45.0, 60.0, 180.0, 210.0}) {
        in = v;
        fil.update();
        const double expected = tan_deg(v, factor_outer, factor_inner, phase, offset);
        BOOST_TEST(close(*out, expected, 1e-6),
                   "filter_tangent(" + std::to_string(v) + ") expected " +
                       std::to_string(expected) + " got " + std::to_string(*out));
    }

    factor_outer = 2.0;
    factor_inner = 0.5;
    phase = 15.0;
    offset = 1.5;
    in = 60.0;
    fil.update();
    const double expected = tan_deg(in, factor_outer, factor_inner, phase, offset);
    BOOST_TEST(close(*out, expected, 1e-6),
               "filter_tangent parameterised expected " + std::to_string(expected) +
                   " got " + std::to_string(*out));
}

BOOST_AUTO_TEST_CASE(test_filter_triangle) {
    spdlog::set_level(spdlog::level::debug);
    filter_triangle fil = filter_triangle();
    double in = 0.0;
    double factor_outer = 1.0;
    double factor_inner = 1.0;
    double phase = 0.0;
    double offset = 0.0;
    const double* out = setup_trig(fil, &in, &factor_outer, &factor_inner, &phase, &offset);

    for (double v : {0.0, 45.0, 90.0, 135.0, 180.0, 225.0, 270.0, 315.0}) {
        in = v;
        fil.update();
        const double expected = triangle(v, factor_outer, factor_inner, phase, offset);
        BOOST_TEST(close(*out, expected),
                   "filter_triangle(" + std::to_string(v) + ") expected " +
                       std::to_string(expected) + " got " + std::to_string(*out));
    }

    in = 90.0;
    fil.update();
    BOOST_TEST(close(*out, 1.0),
               "filter_triangle peak at 90 expected 1.0 got " + std::to_string(*out));
    in = 270.0;
    fil.update();
    BOOST_TEST(close(*out, -1.0),
               "filter_triangle trough at 270 expected -1.0 got " + std::to_string(*out));
}

BOOST_AUTO_TEST_CASE(test_filter_sawtooth) {
    spdlog::set_level(spdlog::level::debug);
    filter_sawtooth fil = filter_sawtooth();
    double in = 0.0;
    double factor_outer = 1.0;
    double factor_inner = 1.0;
    double phase = 0.0;
    double offset = 0.0;
    const double* out = setup_trig(fil, &in, &factor_outer, &factor_inner, &phase, &offset);

    for (double v : {0.0, 45.0, 90.0, 135.0, 180.0, 225.0, 270.0, 315.0}) {
        in = v;
        fil.update();
        const double expected = sawtooth(v, factor_outer, factor_inner, phase, offset);
        BOOST_TEST(close(*out, expected),
                   "filter_sawtooth(" + std::to_string(v) + ") expected " +
                       std::to_string(expected) + " got " + std::to_string(*out));
    }
}

BOOST_AUTO_TEST_CASE(test_filter_square) {
    spdlog::set_level(spdlog::level::debug);
    filter_square fil = filter_square();
    double in = 0.0;
    double factor_outer = 1.0;
    double factor_inner = 1.0;
    double phase = 0.0;
    double offset = 0.0;
    double length = 180.0;
    const double* out = setup_square(fil, &in, &factor_outer, &factor_inner, &phase, &offset, &length);

    for (double l : {90.0, 180.0, 270.0}) {
        length = l;
        for (double v : {0.0, 90.0, 180.0, 270.0}) {
            in = v;
            fil.update();
            const double expected = square(v, factor_outer, factor_inner, phase, offset, length);
            BOOST_TEST(close(*out, expected),
                       "filter_square(v=" + std::to_string(v) + ", l=" + std::to_string(l) +
                           ") expected " + std::to_string(expected) +
                           " got " + std::to_string(*out));
        }
    }
}
