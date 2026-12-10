#include "asio/cli/cli.hpp"

#include <algorithm>
#include <cctype>
#include <charconv>
#include <cmath>
#include <stdexcept>
#include <string_view>

namespace asio {

namespace {

std::size_t parse_frame_index(std::string_view sv) {
    std::size_t value = 0;
    const auto [ptr, ec] = std::from_chars(sv.data(), sv.data() + sv.size(), value);
    if (ec != std::errc{} || ptr != sv.data() + sv.size()) {
        throw std::invalid_argument("Invalid frame index: " + std::string(sv));
    }
    return value;
}

double parse_timestamp(std::string_view sv) {
    std::size_t processed = 0;
    double value = 0.0;
    try {
        value = std::stod(std::string(sv), &processed);
    } catch (const std::exception&) {
        throw std::invalid_argument("Invalid timestamp: " + std::string(sv));
    }
    if (processed != sv.size() || !std::isfinite(value) || value < 0.0) {
        throw std::invalid_argument("Timestamp must be a non-negative number: " + std::string(sv));
    }
    return value;
}

bool has_image_extension(const std::filesystem::path& path) {
    std::string ext = path.extension().string();
    std::transform(ext.begin(), ext.end(), ext.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return ext == ".png" || ext == ".jpg" || ext == ".jpeg" || ext == ".webp";
}

} // namespace

std::string CliParser::usage() {
    return "Usage: asio -i <audio_file> [-o <output>] [-c <config.json>] [--shape circle|line] "
           "[--title <text>] [--artist <text>] [--logo <image>] [--font <ttf>] [--progress-bar] "
           "[--no-glow] [--draft] [--frame <n> | --time <sec>]\n"
           "\n"
           "Options:\n"
           "  -i, --input <path>     Input audio file (.mp3, .wav, .flac)\n"
           "  -o, --output <path>    Output file (default: output.mp4, or output.png in single-frame mode)\n"
           "  -c, --config <path>    JSON configuration file\n"
           "  -s, --shape <type>     Override visual shape (circle or line)\n"
           "      --title <text>     Overlay track title\n"
           "      --artist <text>    Overlay artist name\n"
           "      --logo <path>      Overlay logo image (.png, .jpg)\n"
           "      --font <path>      TrueType font file (.ttf) for text overlays\n"
           "      --progress-bar     Enable playback progress bar overlay\n"
           "      --frame <index>    Render a single frame by 0-based index\n"
           "      --time <seconds>   Render a single frame at the given timestamp\n"
           "      --no-glow          Disable glow post-processing\n"
           "      --draft            Render at half resolution without glow for fast preview\n"
           "  -h, --help             Show this help message\n";
}

CliParseResult CliParser::parse(int argc, const char* const* argv) {
    if (argc < 0 || (argc > 0 && argv == nullptr)) {
        throw std::invalid_argument("Invalid argument vector");
    }

    CliParseResult result;

    auto require_value = [&](int& index, std::string_view flag) -> std::string_view {
        if (index + 1 >= argc || argv[index + 1] == nullptr) {
            throw std::invalid_argument("Missing value for option: " + std::string(flag));
        }
        ++index;
        return argv[index];
    };

    for (int i = 1; i < argc; ++i) {
        if (argv[i] == nullptr) {
            throw std::invalid_argument("Argument vector contains a null entry");
        }
        const std::string_view arg = argv[i];

        if (arg == "-h" || arg == "--help") {
            result.help_requested = true;
            return result;
        }
        if (arg == "-i" || arg == "--input") {
            result.options.input_audio = require_value(i, arg);
        } else if (arg == "-o" || arg == "--output") {
            result.options.output_path = require_value(i, arg);
        } else if (arg == "-c" || arg == "--config") {
            result.options.config_path = std::filesystem::path(require_value(i, arg));
        } else if (arg == "-s" || arg == "--shape") {
            const std::string_view shape = require_value(i, arg);
            if (shape == "circle") {
                result.options.shape_override = ShapeType::Circle;
            } else if (shape == "line") {
                result.options.shape_override = ShapeType::Line;
            } else {
                throw std::invalid_argument("Invalid shape: " + std::string(shape));
            }
        } else if (arg == "--frame") {
            result.options.frame_index = parse_frame_index(require_value(i, arg));
        } else if (arg == "--time") {
            result.options.timestamp_sec = parse_timestamp(require_value(i, arg));
        } else if (arg == "--no-glow") {
            result.options.disable_glow = true;
        } else if (arg == "--draft") {
            result.options.draft = true;
        } else if (arg == "--title") {
            result.options.title = std::string(require_value(i, "--title"));
        } else if (arg == "--artist") {
            result.options.artist = std::string(require_value(i, "--artist"));
        } else if (arg == "--logo") {
            result.options.logo_path = require_value(i, "--logo");
        } else if (arg == "--font") {
            result.options.font_path = require_value(i, "--font");
        } else if (arg == "--progress-bar") {
            result.options.progress_bar = true;
        } else {
            throw std::invalid_argument("Unknown option: " + std::string(arg));
        }
    }

    if (result.options.input_audio.empty()) {
        throw std::invalid_argument("Input audio file is required (-i / --input)");
    }
    if (result.options.frame_index && result.options.timestamp_sec) {
        throw std::invalid_argument("Options --frame and --time cannot be used together");
    }

    result.options.single_frame = result.options.frame_index.has_value() ||
                                  result.options.timestamp_sec.has_value() ||
                                  has_image_extension(result.options.output_path);

    if (result.options.output_path.empty()) {
        result.options.output_path = result.options.single_frame ? "output.png" : "output.mp4";
    }

    return result;
}

} // namespace asio