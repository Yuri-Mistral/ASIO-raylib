#pragma once

#include "asio/core/types.hpp"

#include <cstddef>
#include <filesystem>
#include <optional>
#include <string>

namespace asio {

struct CliOptions {
    std::filesystem::path input_audio;
    std::filesystem::path output_path;
    std::optional<std::filesystem::path> config_path;
    std::optional<ShapeType> shape_override;
    std::optional<std::size_t> frame_index;
    std::optional<double> timestamp_sec;
    std::optional<std::string> title;
    std::optional<std::string> artist;
    std::optional<std::filesystem::path> logo_path;
    std::optional<std::filesystem::path> font_path;
    bool progress_bar = false;
    bool single_frame = false;
    bool disable_glow = false;
    bool draft = false;
};

struct CliParseResult {
    CliOptions options;
    bool help_requested = false;
};

class CliParser {
public:
    static CliParseResult parse(int argc, const char* const* argv);
    static std::string usage();
};

} // namespace asio