#include "asio/core/config_loader.hpp"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <fstream>
#include <nlohmann/json.hpp>
#include <sstream>
#include <stdexcept>
#include <string>

namespace asio {

namespace {

using json = nlohmann::json;

int require_int(const json& obj, const char* key) {
    if (!obj.at(key).is_number_integer()) {
        throw std::invalid_argument(std::string("Field '") + key + "' must be an integer");
    }
    return obj.at(key).get<int>();
}

float require_float(const json& obj, const char* key) {
    if (!obj.at(key).is_number()) {
        throw std::invalid_argument(std::string("Field '") + key + "' must be a number");
    }
    return obj.at(key).get<float>();
}

bool require_bool(const json& obj, const char* key) {
    if (!obj.at(key).is_boolean()) {
        throw std::invalid_argument(std::string("Field '") + key + "' must be a boolean");
    }
    return obj.at(key).get<bool>();
}

Color require_color(const json& obj, const char* key) {
    if (!obj.at(key).is_string()) {
        throw std::invalid_argument(std::string("Field '") + key + "' must be a hex color string");
    }
    return Color::from_hex(obj.at(key).get<std::string>());
}

Color derive_highlight(Color base) {
    auto lift = [](uint8_t c) -> uint8_t {
        const float v = static_cast<float>(c) + (255.0f - static_cast<float>(c)) * 0.45f;
        return static_cast<uint8_t>(std::clamp(std::lround(v), 0L, 255L));
    };
    return Color{lift(base.r), lift(base.g), lift(base.b), base.a};
}

std::string require_string(const json& obj, const char* key) {
    if (!obj.at(key).is_string()) {
        throw std::invalid_argument(std::string("Field '") + key + "' must be a string");
    }
    return obj.at(key).get<std::string>();
}

OverlayAnchor parse_anchor(std::string_view value, bool allow_center) {
    if (value == "top-left") {
        return OverlayAnchor::TopLeft;
    }
    if (value == "top-center") {
        return OverlayAnchor::TopCenter;
    }
    if (value == "top-right") {
        return OverlayAnchor::TopRight;
    }
    if (value == "bottom-left") {
        return OverlayAnchor::BottomLeft;
    }
    if (value == "bottom-center") {
        return OverlayAnchor::BottomCenter;
    }
    if (value == "bottom-right") {
        return OverlayAnchor::BottomRight;
    }
    if (allow_center && value == "center") {
        return OverlayAnchor::Center;
    }
    throw std::invalid_argument("Unsupported overlay position: " + std::string(value));
}

} // namespace

std::filesystem::path ConfigLoader::resolve_config_path(const std::filesystem::path& path) {
    if (path.native().find(std::filesystem::path::value_type{}) !=
        std::filesystem::path::string_type::npos) {
        throw std::invalid_argument("Config path contains a null character");
    }
    if (path.empty()) {
        throw std::runtime_error("Config file does not exist: ");
    }
    if (std::filesystem::exists(path)) {
        return path;
    }

    if (!path.has_parent_path()) {
        std::string filename = path.filename().string();
        if (path.extension() != ".json") {
            filename += ".json";
        }

        const std::filesystem::path local_candidate = std::filesystem::path("configs") / filename;
        if (std::filesystem::exists(local_candidate)) {
            return local_candidate;
        }

        if (const char* home = std::getenv("HOME"); home != nullptr && home[0] != '\0') {
            const std::filesystem::path user_candidate =
                std::filesystem::path(home) / ".config" / "asio" / filename;
            if (std::filesystem::exists(user_candidate)) {
                return user_candidate;
            }
        }

#ifdef ASIO_INSTALL_DATADIR
        const std::filesystem::path system_candidate =
            std::filesystem::path(ASIO_INSTALL_DATADIR) / "configs" / filename;
        if (std::filesystem::exists(system_candidate)) {
            return system_candidate;
        }
#endif
    }

    throw std::runtime_error("Config file does not exist: " + path.string());
}

RenderConfig ConfigLoader::load_from_file(const std::filesystem::path& path) {
    const std::filesystem::path resolved = resolve_config_path(path);
    std::ifstream file(resolved);
    if (!file) {
        throw std::runtime_error("Failed to open config file: " + resolved.string());
    }
    std::ostringstream buffer;
    buffer << file.rdbuf();
    if (file.bad()) {
        throw std::runtime_error("Failed to read config file: " + resolved.string());
    }
    return load_from_string(buffer.str());
}

RenderConfig ConfigLoader::load_from_string(std::string_view json_text) {
    json root;
    try {
        root = json::parse(json_text);
    } catch (const json::parse_error& e) {
        throw std::invalid_argument(std::string("Invalid JSON configuration: ") + e.what());
    }

    if (!root.is_object()) {
        throw std::invalid_argument("Configuration root must be a JSON object");
    }

    RenderConfig config;

    if (root.contains("video")) {
        const auto& video = root.at("video");
        if (!video.is_object()) {
            throw std::invalid_argument("'video' must be a JSON object");
        }
        if (video.contains("width")) {
            config.width = require_int(video, "width");
        }
        if (video.contains("height")) {
            config.height = require_int(video, "height");
        }
        if (video.contains("fps")) {
            config.fps = require_int(video, "fps");
        }
    }

    if (root.contains("audio")) {
        const auto& audio = root.at("audio");
        if (!audio.is_object()) {
            throw std::invalid_argument("'audio' must be a JSON object");
        }
        if (audio.contains("fft_size")) {
            config.fft_size = require_int(audio, "fft_size");
        }
        if (audio.contains("smoothing")) {
            config.smoothing = require_float(audio, "smoothing");
        }
        if (audio.contains("low_max_hz")) {
            config.low_max_hz = require_float(audio, "low_max_hz");
        }
        if (audio.contains("mid_max_hz")) {
            config.mid_max_hz = require_float(audio, "mid_max_hz");
        }
    }

    if (root.contains("visual")) {
        const auto& visual = root.at("visual");
        if (!visual.is_object()) {
            throw std::invalid_argument("'visual' must be a JSON object");
        }
        if (visual.contains("shape")) {
            if (!visual.at("shape").is_string()) {
                throw std::invalid_argument("'shape' must be a string");
            }
            const std::string shape_str = visual.at("shape").get<std::string>();
            if (shape_str == "circle") {
                config.shape = ShapeType::Circle;
            } else if (shape_str == "line") {
                config.shape = ShapeType::Line;
            } else {
                throw std::invalid_argument("Unsupported shape type: " + shape_str);
            }
        }
        if (visual.contains("background_color")) {
            config.background_color = require_color(visual, "background_color");
        }
        if (visual.contains("colors")) {
            const auto& colors = visual.at("colors");
            if (!colors.is_object()) {
                throw std::invalid_argument("'colors' must be a JSON object");
            }
            if (colors.contains("low")) {
                config.low_color = require_color(colors, "low");
            }
            if (colors.contains("mid")) {
                config.mid_color = require_color(colors, "mid");
            }
            if (colors.contains("high")) {
                config.high_color = require_color(colors, "high");
            }
        }

        config.low_color_end = config.low_color;
        config.mid_color_end = config.mid_color;
        config.high_color_end = config.high_color;

        if (visual.contains("gradient")) {
            const auto& grad = visual.at("gradient");
            if (!grad.is_object()) {
                throw std::invalid_argument("'gradient' must be a JSON object");
            }
            if (grad.contains("type")) {
                if (!grad.at("type").is_string()) {
                    throw std::invalid_argument("'gradient.type' must be a string");
                }
                const std::string grad_str = grad.at("type").get<std::string>();
                if (grad_str == "none") {
                    config.gradient_type = GradientType::None;
                } else if (grad_str == "radial") {
                    config.gradient_type = GradientType::Radial;
                } else if (grad_str == "vertical") {
                    config.gradient_type = GradientType::Vertical;
                } else {
                    throw std::invalid_argument("Unsupported gradient type: " + grad_str);
                }
            }
            if (config.gradient_type != GradientType::None) {
                config.low_color_end = derive_highlight(config.low_color);
                config.mid_color_end = derive_highlight(config.mid_color);
                config.high_color_end = derive_highlight(config.high_color);
            }
            if (grad.contains("colors_end")) {
                const auto& end_colors = grad.at("colors_end");
                if (!end_colors.is_object()) {
                    throw std::invalid_argument("'gradient.colors_end' must be a JSON object");
                }
                if (end_colors.contains("low")) {
                    config.low_color_end = require_color(end_colors, "low");
                }
                if (end_colors.contains("mid")) {
                    config.mid_color_end = require_color(end_colors, "mid");
                }
                if (end_colors.contains("high")) {
                    config.high_color_end = require_color(end_colors, "high");
                }
            }
        }

        if (visual.contains("spikes")) {
            const auto& spikes = visual.at("spikes");
            if (spikes.is_number_integer()) {
                const int base = spikes.get<int>();
                config.low_spikes = base;
                config.mid_spikes =
                    std::clamp(static_cast<int>(std::lround(base * (40.0 / 28.0))), 3, 512);
                config.high_spikes =
                    std::clamp(static_cast<int>(std::lround(base * (52.0 / 28.0))), 3, 512);
            } else if (spikes.is_object()) {
                if (spikes.contains("low")) {
                    config.low_spikes = require_int(spikes, "low");
                }
                if (spikes.contains("mid")) {
                    config.mid_spikes = require_int(spikes, "mid");
                }
                if (spikes.contains("high")) {
                    config.high_spikes = require_int(spikes, "high");
                }
            } else {
                throw std::invalid_argument("'spikes' must be an integer or an object");
            }
        }

        if (visual.contains("rotation_speed")) {
            config.rotation_speed = require_float(visual, "rotation_speed");
        }
        if (visual.contains("line_thickness")) {
            config.line_thickness = require_float(visual, "line_thickness");
        }
        if (visual.contains("amplitude")) {
            config.amplitude = require_float(visual, "amplitude");
        }
        if (visual.contains("glow")) {
            const auto& glow = visual.at("glow");
            if (!glow.is_object()) {
                throw std::invalid_argument("'glow' must be a JSON object");
            }
            if (glow.contains("enabled")) {
                config.glow_enabled = require_bool(glow, "enabled");
            }
            if (glow.contains("radius")) {
                config.glow_radius = require_int(glow, "radius");
            }
            if (glow.contains("intensity")) {
                config.glow_intensity = require_float(glow, "intensity");
            }
        }
    }

    if (root.contains("overlay")) {
        const auto& overlay = root.at("overlay");
        if (!overlay.is_object()) {
            throw std::invalid_argument("'overlay' must be a JSON object");
        }
        if (overlay.contains("title")) {
            config.overlay.title = require_string(overlay, "title");
        }
        if (overlay.contains("artist")) {
            config.overlay.artist = require_string(overlay, "artist");
        }
        if (overlay.contains("font")) {
            config.overlay.font_path = require_string(overlay, "font");
        }

        if (overlay.contains("text")) {
            const auto& text = overlay.at("text");
            if (!text.is_object()) {
                throw std::invalid_argument("'overlay.text' must be a JSON object");
            }
            if (text.contains("position")) {
                config.overlay.text_position =
                    parse_anchor(require_string(text, "position"), false);
            }
            if (text.contains("title_size")) {
                config.overlay.title_size = require_int(text, "title_size");
            }
            if (text.contains("artist_size")) {
                config.overlay.artist_size = require_int(text, "artist_size");
            }
            if (text.contains("color")) {
                config.overlay.text_color = require_color(text, "color");
            }
            if (text.contains("artist_color")) {
                config.overlay.artist_color = require_color(text, "artist_color");
            }
            if (text.contains("shadow")) {
                config.overlay.text_shadow = require_bool(text, "shadow");
            }
            if (text.contains("margin")) {
                config.overlay.text_margin = require_int(text, "margin");
            }
        }

        if (overlay.contains("logo")) {
            const auto& logo = overlay.at("logo");
            if (!logo.is_object()) {
                throw std::invalid_argument("'overlay.logo' must be a JSON object");
            }
            if (logo.contains("path")) {
                config.overlay.logo_path = require_string(logo, "path");
            }
            if (logo.contains("position")) {
                config.overlay.logo_position =
                    parse_anchor(require_string(logo, "position"), true);
            }
            if (logo.contains("size")) {
                config.overlay.logo_size = require_int(logo, "size");
            }
            if (logo.contains("opacity")) {
                config.overlay.logo_opacity = require_float(logo, "opacity");
            }
            if (logo.contains("margin")) {
                config.overlay.logo_margin = require_int(logo, "margin");
            }
        }

        if (overlay.contains("progress_bar")) {
            const auto& bar = overlay.at("progress_bar");
            if (!bar.is_object()) {
                throw std::invalid_argument("'overlay.progress_bar' must be a JSON object");
            }
            if (bar.contains("enabled")) {
                config.overlay.progress_bar_enabled = require_bool(bar, "enabled");
            }
            if (bar.contains("position")) {
                const std::string pos = require_string(bar, "position");
                if (pos == "bottom") {
                    config.overlay.progress_bar_position = BarPosition::Bottom;
                } else if (pos == "top") {
                    config.overlay.progress_bar_position = BarPosition::Top;
                } else {
                    throw std::invalid_argument("Unsupported progress_bar position: " + pos);
                }
            }
            if (bar.contains("height")) {
                config.overlay.progress_bar_height = require_int(bar, "height");
            }
            if (bar.contains("color")) {
                config.overlay.progress_bar_color = require_color(bar, "color");
            }
            if (bar.contains("background_color")) {
                config.overlay.progress_bar_bg_color = require_color(bar, "background_color");
            }
        }
    }

    validate(config);
    return config;
}

void ConfigLoader::validate_video(int width, int height, int fps) {
    if (width <= 0 || height <= 0 || width > 16384 || height > 16384) {
        throw std::invalid_argument("Video dimensions must be between 1 and 16384");
    }
    if ((width % 2) != 0 || (height % 2) != 0) {
        throw std::invalid_argument("Video width and height must be even integers");
    }
    if (static_cast<long long>(width) * static_cast<long long>(height) > 16'000'000LL) {
        throw std::invalid_argument("Video resolution cannot exceed 16 megapixels");
    }
    if (fps < 1 || fps > 1000) {
        throw std::invalid_argument("FPS must be between 1 and 1000");
    }
}

void ConfigLoader::validate(const RenderConfig& config) {
    validate_video(config.width, config.height, config.fps);

    if (config.fft_size <= 0 || (config.fft_size % 2) != 0 || config.fft_size > 1'048'576) {
        throw std::invalid_argument("fft_size must be a positive even integer <= 1048576");
    }
    if (!std::isfinite(config.smoothing) || config.smoothing < 0.0f || config.smoothing > 0.99f) {
        throw std::invalid_argument("smoothing must be within [0.0, 0.99]");
    }
    if (!std::isfinite(config.low_max_hz) || !std::isfinite(config.mid_max_hz) ||
        config.low_max_hz < 20.0f || config.mid_max_hz > 20000.0f ||
        config.low_max_hz >= config.mid_max_hz) {
        throw std::invalid_argument("Invalid frequency cutoff range");
    }
    if (config.low_spikes < 3 || config.low_spikes > 512 || config.mid_spikes < 3 ||
        config.mid_spikes > 512 || config.high_spikes < 3 || config.high_spikes > 512) {
        throw std::invalid_argument("Spikes count must be within [3, 512]");
    }
    if (!std::isfinite(config.rotation_speed) || config.rotation_speed < -100.0f ||
        config.rotation_speed > 100.0f) {
        throw std::invalid_argument("rotation_speed must be within [-100.0, 100.0]");
    }
    if (!std::isfinite(config.line_thickness) || config.line_thickness < 0.0f ||
        config.line_thickness > 100.0f) {
        throw std::invalid_argument("line_thickness must be within [0.0, 100.0]");
    }
    if (!std::isfinite(config.amplitude) || config.amplitude < 0.0f || config.amplitude > 10.0f) {
        throw std::invalid_argument("amplitude must be within [0.0, 10.0]");
    }
    if (config.glow_radius < 0 || config.glow_radius > 1024) {
        throw std::invalid_argument("glow.radius must be within [0, 1024]");
    }
    if (!std::isfinite(config.glow_intensity) || config.glow_intensity < 0.0f ||
        config.glow_intensity > 10.0f) {
        throw std::invalid_argument("glow.intensity must be within [0.0, 10.0]");
    }
    const auto& ov = config.overlay;
    if (ov.title_size < 6 || ov.title_size > 512 || ov.artist_size < 6 || ov.artist_size > 512) {
        throw std::invalid_argument("Overlay font sizes must be within [6, 512]");
    }
    if (ov.text_margin < 0 || ov.text_margin > 2048 || ov.logo_margin < 0 ||
        ov.logo_margin > 2048) {
        throw std::invalid_argument("Overlay margins must be within [0, 2048]");
    }
    if (ov.logo_size < 8 || ov.logo_size > 4096) {
        throw std::invalid_argument("overlay.logo.size must be within [8, 4096]");
    }
    if (!std::isfinite(ov.logo_opacity) || ov.logo_opacity < 0.0f || ov.logo_opacity > 1.0f) {
        throw std::invalid_argument("overlay.logo.opacity must be within [0.0, 1.0]");
    }
    if (ov.progress_bar_height < 1 || ov.progress_bar_height > 256) {
        throw std::invalid_argument("overlay.progress_bar.height must be within [1, 256]");
    }
}

} // namespace asio