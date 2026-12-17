#include "asio/cli/cli.hpp"

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>
#include <stdexcept>
#include <vector>

TEST_CASE("CliParser parses all flags and help option", "[cli]") {
    const std::vector<const char*> args = {
        "asio", "-i",   "track.mp3", "-o",     "out.mp4", "-c", "configs/default.json",
        "-s",   "line", "--no-glow", "--draft"};

    const auto res = asio::CliParser::parse(static_cast<int>(args.size()), args.data());
    REQUIRE_FALSE(res.help_requested);
    REQUIRE(res.options.input_audio == "track.mp3");
    REQUIRE(res.options.output_path == "out.mp4");
    REQUIRE(res.options.config_path.has_value());
    REQUIRE(*res.options.config_path == "configs/default.json");
    REQUIRE(res.options.shape_override == asio::ShapeType::Line);
    REQUIRE(res.options.disable_glow);
    REQUIRE(res.options.draft);
    REQUIRE_FALSE(res.options.single_frame);

    const std::vector<const char*> help_args = {"asio", "--help"};
    const auto help_res =
        asio::CliParser::parse(static_cast<int>(help_args.size()), help_args.data());
    REQUIRE(help_res.help_requested);
    REQUIRE_FALSE(asio::CliParser::usage().empty());
}

TEST_CASE("CliParser handles single-frame options and default extensions", "[cli]") {
    const std::vector<const char*> frame_args = {"asio", "-i", "track.mp3", "--frame", "42"};
    const auto frame_res =
        asio::CliParser::parse(static_cast<int>(frame_args.size()), frame_args.data());
    REQUIRE(frame_res.options.single_frame);
    REQUIRE_FALSE(frame_res.options.draft);
    REQUIRE(frame_res.options.frame_index == 42);
    REQUIRE(frame_res.options.output_path == "output.png");

    const std::vector<const char*> time_args = {"asio", "-i", "track.mp3", "--time", "12.5"};
    const auto time_res =
        asio::CliParser::parse(static_cast<int>(time_args.size()), time_args.data());
    REQUIRE(time_res.options.single_frame);
    REQUIRE(time_res.options.timestamp_sec.has_value());
    REQUIRE_THAT(*time_res.options.timestamp_sec, Catch::Matchers::WithinAbs(12.5, 1e-6));
    REQUIRE(time_res.options.output_path == "output.png");

    const std::vector<const char*> png_args = {"asio", "-i", "track.mp3", "-o", "preview.png"};
    const auto png_res = asio::CliParser::parse(static_cast<int>(png_args.size()), png_args.data());
    REQUIRE(png_res.options.single_frame);
    REQUIRE_FALSE(png_res.options.frame_index.has_value());
    REQUIRE_FALSE(png_res.options.timestamp_sec.has_value());
}

TEST_CASE("CliParser rejects missing or invalid arguments", "[cli]") {
    const std::vector<const char*> missing_input = {"asio", "-o", "out.mp4"};
    REQUIRE_THROWS_AS(
        asio::CliParser::parse(static_cast<int>(missing_input.size()), missing_input.data()),
        std::invalid_argument);

    const std::vector<const char*> bad_shape = {"asio", "-i", "a.mp3", "-s", "hexagon"};
    REQUIRE_THROWS_AS(asio::CliParser::parse(static_cast<int>(bad_shape.size()), bad_shape.data()),
                      std::invalid_argument);

    const std::vector<const char*> both_frame_time = {"asio", "-i",     "a.mp3", "--frame",
                                                      "10",   "--time", "1.0"};
    REQUIRE_THROWS_AS(
        asio::CliParser::parse(static_cast<int>(both_frame_time.size()), both_frame_time.data()),
        std::invalid_argument);

    const std::vector<const char*> missing_val = {"asio", "-i"};
    REQUIRE_THROWS_AS(
        asio::CliParser::parse(static_cast<int>(missing_val.size()), missing_val.data()),
        std::invalid_argument);

    const std::vector<const char*> unknown_flag = {"asio", "-i", "a.mp3", "--unknown"};
    REQUIRE_THROWS_AS(
        asio::CliParser::parse(static_cast<int>(unknown_flag.size()), unknown_flag.data()),
        std::invalid_argument);
}

TEST_CASE("CliParser parses overlay flags and rejects missing overlay values", "[cli][overlay]") {
    const std::vector<const char*> args = {"asio",
                                           "-i",
                                           "track.mp3",
                                           "--title",
                                           "Solar Drift",
                                           "--artist",
                                           "Nadia",
                                           "--logo",
                                           "logo.png",
                                           "--font",
                                           "font.ttf",
                                           "--progress-bar"};

    const auto res = asio::CliParser::parse(static_cast<int>(args.size()), args.data());
    REQUIRE(res.options.title == "Solar Drift");
    REQUIRE(res.options.artist == "Nadia");
    REQUIRE(res.options.logo_path.has_value());
    REQUIRE(*res.options.logo_path == "logo.png");
    REQUIRE(res.options.font_path.has_value());
    REQUIRE(*res.options.font_path == "font.ttf");
    REQUIRE(res.options.progress_bar);

    const std::vector<const char*> missing_title = {"asio", "-i", "track.mp3", "--title"};
    REQUIRE_THROWS_AS(
        asio::CliParser::parse(static_cast<int>(missing_title.size()), missing_title.data()),
        std::invalid_argument);

    const std::vector<const char*> missing_logo = {"asio", "-i", "track.mp3", "--logo"};
    REQUIRE_THROWS_AS(
        asio::CliParser::parse(static_cast<int>(missing_logo.size()), missing_logo.data()),
        std::invalid_argument);
}