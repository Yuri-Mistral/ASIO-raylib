#include "asio/render/overlay_renderer.hpp"

#include "asio/core/config_loader.hpp"
#include "asio/render/canvas.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

#include <stb_image.h>
#include <stb_truetype.h>

namespace asio {

namespace {

std::vector<uint32_t> decode_utf8(std::string_view text) {
    std::vector<uint32_t> codepoints;
    codepoints.reserve(text.size());

    std::size_t i = 0;
    while (i < text.size()) {
        const auto c0 = static_cast<uint8_t>(text[i]);
        if (c0 < 0x80) {
            codepoints.push_back(c0);
            i += 1;
        } else if ((c0 & 0xE0) == 0xC0 && i + 1 < text.size()) {
            const uint32_t cp =
                ((c0 & 0x1Fu) << 6) | (static_cast<uint8_t>(text[i + 1]) & 0x3Fu);
            codepoints.push_back(cp);
            i += 2;
        } else if ((c0 & 0xF0) == 0xE0 && i + 2 < text.size()) {
            const uint32_t cp = ((c0 & 0x0Fu) << 12) |
                                ((static_cast<uint8_t>(text[i + 1]) & 0x3Fu) << 6) |
                                (static_cast<uint8_t>(text[i + 2]) & 0x3Fu);
            codepoints.push_back(cp);
            i += 3;
        } else if ((c0 & 0xF8) == 0xF0 && i + 3 < text.size()) {
            const uint32_t cp = ((c0 & 0x07u) << 18) |
                                ((static_cast<uint8_t>(text[i + 1]) & 0x3Fu) << 12) |
                                ((static_cast<uint8_t>(text[i + 2]) & 0x3Fu) << 6) |
                                (static_cast<uint8_t>(text[i + 3]) & 0x3Fu);
            codepoints.push_back(cp);
            i += 4;
        } else {
            codepoints.push_back('?');
            i += 1;
        }
    }
    return codepoints;
}

// Police bitmap 8x8 de secours si aucune police TTF système n'est disponible
std::array<uint8_t, 8> fallback_glyph_8x8(uint32_t cp) {
    switch (cp) {
        case 'A': case 'a': return {0x18, 0x3C, 0x66, 0x66, 0x7E, 0x66, 0x66, 0x00};
        case 'B': case 'b': return {0x7C, 0x66, 0x66, 0x7C, 0x66, 0x66, 0x7C, 0x00};
        case 'C': case 'c': return {0x3C, 0x66, 0x60, 0x60, 0x60, 0x66, 0x3C, 0x00};
        case 'D': case 'd': return {0x78, 0x6C, 0x66, 0x66, 0x66, 0x6C, 0x78, 0x00};
        case 'E': case 'e': return {0x7E, 0x60, 0x60, 0x7C, 0x60, 0x60, 0x7E, 0x00};
        case 'F': case 'f': return {0x7E, 0x60, 0x60, 0x7C, 0x60, 0x60, 0x60, 0x00};
        case 'G': case 'g': return {0x3C, 0x66, 0x60, 0x6E, 0x66, 0x66, 0x3E, 0x00};
        case 'H': case 'h': return {0x66, 0x66, 0x66, 0x7E, 0x66, 0x66, 0x66, 0x00};
        case 'I': case 'i': return {0x3C, 0x18, 0x18, 0x18, 0x18, 0x18, 0x3C, 0x00};
        case 'J': case 'j': return {0x1E, 0x0C, 0x0C, 0x0C, 0x0C, 0x6C, 0x38, 0x00};
        case 'K': case 'k': return {0x66, 0x6C, 0x78, 0x70, 0x78, 0x6C, 0x66, 0x00};
        case 'L': case 'l': return {0x60, 0x60, 0x60, 0x60, 0x60, 0x60, 0x7E, 0x00};
        case 'M': case 'm': return {0x63, 0x77, 0x7F, 0x6B, 0x63, 0x63, 0x63, 0x00};
        case 'N': case 'n': return {0x66, 0x76, 0x7E, 0x7E, 0x6E, 0x66, 0x66, 0x00};
        case 'O': case 'o': return {0x3C, 0x66, 0x66, 0x66, 0x66, 0x66, 0x3C, 0x00};
        case 'P': case 'p': return {0x7C, 0x66, 0x66, 0x7C, 0x60, 0x60, 0x60, 0x00};
        case 'Q': case 'q': return {0x3C, 0x66, 0x66, 0x66, 0x6A, 0x6C, 0x36, 0x00};
        case 'R': case 'r': return {0x7C, 0x66, 0x66, 0x7C, 0x6C, 0x66, 0x66, 0x00};
        case 'S': case 's': return {0x3C, 0x66, 0x60, 0x3C, 0x06, 0x66, 0x3C, 0x00};
        case 'T': case 't': return {0x7E, 0x18, 0x18, 0x18, 0x18, 0x18, 0x18, 0x00};
        case 'U': case 'u': return {0x66, 0x66, 0x66, 0x66, 0x66, 0x66, 0x3C, 0x00};
        case 'V': case 'v': return {0x66, 0x66, 0x66, 0x66, 0x66, 0x3C, 0x18, 0x00};
        case 'W': case 'w': return {0x63, 0x63, 0x63, 0x6B, 0x7F, 0x77, 0x63, 0x00};
        case 'X': case 'x': return {0x66, 0x66, 0x3C, 0x18, 0x3C, 0x66, 0x66, 0x00};
        case 'Y': case 'y': return {0x66, 0x66, 0x66, 0x3C, 0x18, 0x18, 0x18, 0x00};
        case 'Z': case 'z': return {0x7E, 0x06, 0x0C, 0x18, 0x30, 0x60, 0x7E, 0x00};
        case '0': return {0x3C, 0x66, 0x6E, 0x76, 0x66, 0x66, 0x3C, 0x00};
        case '1': return {0x18, 0x38, 0x18, 0x18, 0x18, 0x18, 0x7E, 0x00};
        case '2': return {0x3C, 0x66, 0x06, 0x0C, 0x18, 0x30, 0x7E, 0x00};
        case '3': return {0x3C, 0x66, 0x06, 0x1C, 0x06, 0x66, 0x3C, 0x00};
        case '4': return {0x0C, 0x1C, 0x3C, 0x6C, 0x7E, 0x0C, 0x0C, 0x00};
        case '5': return {0x7E, 0x60, 0x7C, 0x06, 0x06, 0x66, 0x3C, 0x00};
        case '6': return {0x3C, 0x60, 0x7C, 0x66, 0x66, 0x66, 0x3C, 0x00};
        case '7': return {0x7E, 0x06, 0x0C, 0x18, 0x30, 0x30, 0x30, 0x00};
        case '8': return {0x3C, 0x66, 0x66, 0x3C, 0x66, 0x66, 0x3C, 0x00};
        case '9': return {0x3C, 0x66, 0x66, 0x3E, 0x06, 0x0C, 0x38, 0x00};
        case '-': return {0x00, 0x00, 0x00, 0x7E, 0x00, 0x00, 0x00, 0x00};
        case '_': return {0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x7E, 0x00};
        case '.': return {0x00, 0x00, 0x00, 0x00, 0x00, 0x18, 0x18, 0x00};
        case ',': return {0x00, 0x00, 0x00, 0x00, 0x00, 0x18, 0x18, 0x30};
        case ':': return {0x00, 0x18, 0x18, 0x00, 0x18, 0x18, 0x00, 0x00};
        case '!': return {0x18, 0x18, 0x18, 0x18, 0x18, 0x00, 0x18, 0x00};
        case '?': return {0x3C, 0x66, 0x06, 0x0C, 0x18, 0x00, 0x18, 0x00};
        case '/': return {0x06, 0x0C, 0x18, 0x30, 0x60, 0x40, 0x00, 0x00};
        case '(': return {0x0C, 0x18, 0x30, 0x30, 0x30, 0x18, 0x0C, 0x00};
        case ')': return {0x30, 0x18, 0x0C, 0x0C, 0x0C, 0x18, 0x30, 0x00};
        case '&': return {0x38, 0x6C, 0x38, 0x76, 0xDC, 0xCC, 0x76, 0x00};
        case '\'': return {0x18, 0x18, 0x30, 0x00, 0x00, 0x00, 0x00, 0x00};
        case ' ': return {0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00};
        default: return {0x7E, 0x42, 0x42, 0x42, 0x42, 0x42, 0x7E, 0x00};
    }
}

std::vector<uint8_t> read_binary_file(const std::filesystem::path& path) {
    std::ifstream file(path, std::ios::binary);
    if (!file) {
        throw std::runtime_error("Failed to open file: " + path.string());
    }
    return std::vector<uint8_t>(std::istreambuf_iterator<char>(file),
                                std::istreambuf_iterator<char>());
}

std::vector<uint8_t> resize_rgba_bilinear(const uint8_t* src,
                                          int src_w,
                                          int src_h,
                                          int dst_w,
                                          int dst_h) {
    std::vector<uint8_t> dst(static_cast<std::size_t>(dst_w) * static_cast<std::size_t>(dst_h) * 4,
                             0);
    const float scale_x = static_cast<float>(src_w) / static_cast<float>(dst_w);
    const float scale_y = static_cast<float>(src_h) / static_cast<float>(dst_h);

    for (int y = 0; y < dst_h; ++y) {
        const float fy = (static_cast<float>(y) + 0.5f) * scale_y - 0.5f;
        const int y0 = std::clamp(static_cast<int>(std::floor(fy)), 0, src_h - 1);
        const int y1 = std::min(src_h - 1, y0 + 1);
        const float wy = std::clamp(fy - static_cast<float>(y0), 0.0f, 1.0f);

        for (int x = 0; x < dst_w; ++x) {
            const float fx = (static_cast<float>(x) + 0.5f) * scale_x - 0.5f;
            const int x0 = std::clamp(static_cast<int>(std::floor(fx)), 0, src_w - 1);
            const int x1 = std::min(src_w - 1, x0 + 1);
            const float wx = std::clamp(fx - static_cast<float>(x0), 0.0f, 1.0f);

            const auto idx00 = (static_cast<std::size_t>(y0) * static_cast<std::size_t>(src_w) +
                                static_cast<std::size_t>(x0)) *
                               4;
            const auto idx10 = (static_cast<std::size_t>(y0) * static_cast<std::size_t>(src_w) +
                                static_cast<std::size_t>(x1)) *
                               4;
            const auto idx01 = (static_cast<std::size_t>(y1) * static_cast<std::size_t>(src_w) +
                                static_cast<std::size_t>(x0)) *
                               4;
            const auto idx11 = (static_cast<std::size_t>(y1) * static_cast<std::size_t>(src_w) +
                                static_cast<std::size_t>(x1)) *
                               4;

            const auto dst_idx = (static_cast<std::size_t>(y) * static_cast<std::size_t>(dst_w) +
                                  static_cast<std::size_t>(x)) *
                                 4;

            for (std::size_t c = 0; c < 4; ++c) {
                const float top = static_cast<float>(src[idx00 + c]) * (1.0f - wx) +
                                  static_cast<float>(src[idx10 + c]) * wx;
                const float bot = static_cast<float>(src[idx01 + c]) * (1.0f - wx) +
                                  static_cast<float>(src[idx11 + c]) * wx;
                const float val = top * (1.0f - wy) + bot * wy;
                dst[dst_idx + c] = static_cast<uint8_t>(std::clamp(std::lround(val), 0L, 255L));
            }
        }
    }
    return dst;
}

int measure_text_width(const stbtt_fontinfo* font,
                       bool has_ttf,
                       std::string_view text,
                       int pixel_height) {
    const auto cps = decode_utf8(text);
    if (cps.empty()) {
        return 0;
    }

    if (!has_ttf) {
        const int scale = std::max(1, pixel_height / 8);
        return static_cast<int>(cps.size()) * (8 * scale + scale) - scale;
    }

    const float scale = stbtt_ScaleForPixelHeight(font, static_cast<float>(pixel_height));
    float width = 0.0f;
    for (std::size_t i = 0; i < cps.size(); ++i) {
        int advance = 0;
        int lsb = 0;
        stbtt_GetCodepointHMetrics(font, static_cast<int>(cps[i]), &advance, &lsb);
        width += static_cast<float>(advance) * scale;
        if (i + 1 < cps.size()) {
            const int kern = stbtt_GetCodepointKernAdvance(
                font, static_cast<int>(cps[i]), static_cast<int>(cps[i + 1]));
            width += static_cast<float>(kern) * scale;
        }
    }
    return static_cast<int>(std::ceil(width));
}

void draw_text_line(ImageBuffer& buffer,
                    const stbtt_fontinfo* font,
                    bool has_ttf,
                    std::string_view text,
                    int x,
                    int y_top,
                    int pixel_height,
                    Color color) {
    const auto cps = decode_utf8(text);
    if (cps.empty()) {
        return;
    }

    if (!has_ttf) {
        const int scale = std::max(1, pixel_height / 8);
        int cursor_x = x;
        for (uint32_t cp : cps) {
            const auto rows = fallback_glyph_8x8(cp);
            for (int r = 0; r < 8; ++r) {
                for (int c = 0; c < 8; ++c) {
                    if ((rows[static_cast<std::size_t>(r)] & (1u << (7 - c))) != 0) {
                        for (int dy = 0; dy < scale; ++dy) {
                            for (int dx = 0; dx < scale; ++dx) {
                                canvas::blend_pixel(
                                    buffer, cursor_x + c * scale + dx, y_top + r * scale + dy, color, 1.0f);
                            }
                        }
                    }
                }
            }
            cursor_x += 9 * scale;
        }
        return;
    }

    const float scale = stbtt_ScaleForPixelHeight(font, static_cast<float>(pixel_height));
    int ascent = 0;
    int descent = 0;
    int line_gap = 0;
    stbtt_GetFontVMetrics(font, &ascent, &descent, &line_gap);
    const int baseline = y_top + static_cast<int>(std::lround(static_cast<float>(ascent) * scale));

    float cursor_x = static_cast<float>(x);
    for (std::size_t i = 0; i < cps.size(); ++i) {
        const int cp = static_cast<int>(cps[i]);
        int advance = 0;
        int lsb = 0;
        stbtt_GetCodepointHMetrics(font, cp, &advance, &lsb);

        int c_x0 = 0;
        int c_y0 = 0;
        int c_x1 = 0;
        int c_y1 = 0;
        const float shift_x = cursor_x - std::floor(cursor_x);
        stbtt_GetCodepointBitmapBoxSubpixel(
            font, cp, scale, scale, shift_x, 0.0f, &c_x0, &c_y0, &c_x1, &c_y1);

        const int gw = c_x1 - c_x0;
        const int gh = c_y1 - c_y0;
        if (gw > 0 && gh > 0) {
            std::vector<uint8_t> glyph_bmp(static_cast<std::size_t>(gw) * static_cast<std::size_t>(gh),
                                           0);
            stbtt_MakeCodepointBitmapSubpixel(
                font, glyph_bmp.data(), gw, gh, gw, scale, scale, shift_x, 0.0f, cp);

            const int dst_x0 = static_cast<int>(std::floor(cursor_x)) + c_x0;
            const int dst_y0 = baseline + c_y0;

            for (int gy = 0; gy < gh; ++gy) {
                for (int gx = 0; gx < gw; ++gx) {
                    const uint8_t cov =
                        glyph_bmp[static_cast<std::size_t>(gy) * static_cast<std::size_t>(gw) +
                                  static_cast<std::size_t>(gx)];
                    if (cov > 0) {
                        canvas::blend_pixel(
                            buffer, dst_x0 + gx, dst_y0 + gy, color, static_cast<float>(cov) / 255.0f);
                    }
                }
            }
        }

        cursor_x += static_cast<float>(advance) * scale;
        if (i + 1 < cps.size()) {
            const int kern = stbtt_GetCodepointKernAdvance(font, cp, static_cast<int>(cps[i + 1]));
            cursor_x += static_cast<float>(kern) * scale;
        }
    }
}

} // namespace

OverlayRenderer::OverlayRenderer(const RenderConfig& config) : config_(config) {
    ConfigLoader::validate(config_);
    if (!config_.overlay.logo_path.empty()) {
        load_logo();
    }
    if (!config_.overlay.title.empty() || !config_.overlay.artist.empty()) {
        load_font();
    }
}

void OverlayRenderer::load_logo() {
    const std::filesystem::path logo_path(config_.overlay.logo_path);
    if (!std::filesystem::exists(logo_path)) {
        throw std::runtime_error("Logo file does not exist: " + logo_path.string());
    }

    int src_w = 0;
    int src_h = 0;
    int channels = 0;
    uint8_t* raw = stbi_load(logo_path.string().c_str(), &src_w, &src_h, &channels, 4);
    if (raw == nullptr || src_w <= 0 || src_h <= 0) {
        if (raw != nullptr) {
            stbi_image_free(raw);
        }
        throw std::runtime_error("Failed to decode logo image: " + logo_path.string());
    }

    const int max_dim = std::max(src_w, src_h);
    const float scale = static_cast<float>(config_.overlay.logo_size) / static_cast<float>(max_dim);
    const int dst_w = std::max(1, static_cast<int>(std::lround(static_cast<float>(src_w) * scale)));
    const int dst_h = std::max(1, static_cast<int>(std::lround(static_cast<float>(src_h) * scale)));

    logo_.width = dst_w;
    logo_.height = dst_h;
    logo_.rgba = resize_rgba_bilinear(raw, src_w, src_h, dst_w, dst_h);
    stbi_image_free(raw);
}

void OverlayRenderer::load_font() {
    const std::vector<std::filesystem::path> system_candidates = {
        "/System/Library/Fonts/Supplemental/Arial.ttf",
        "/System/Library/Fonts/Helvetica.ttc",
        "/Library/Fonts/Arial.ttf",
        "/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf",
        "/usr/share/fonts/truetype/liberation/LiberationSans-Regular.ttf",
        "/usr/share/fonts/TTF/DejaVuSans.ttf"};

    std::filesystem::path chosen;
    if (!config_.overlay.font_path.empty()) {
        chosen = config_.overlay.font_path;
        if (!std::filesystem::exists(chosen)) {
            throw std::runtime_error("Font file does not exist: " + chosen.string());
        }
    } else {
        for (const auto& candidate : system_candidates) {
            if (std::filesystem::exists(candidate)) {
                chosen = candidate;
                break;
            }
        }
    }

    if (chosen.empty()) {
        has_ttf_font_ = false;
        return;
    }

    font_data_ = read_binary_file(chosen);
    stbtt_fontinfo info{};
    const int offset = stbtt_GetFontOffsetForIndex(font_data_.data(), 0);
    if (offset < 0 || stbtt_InitFont(&info, font_data_.data(), offset) == 0) {
        if (!config_.overlay.font_path.empty()) {
            throw std::runtime_error("Invalid TrueType font file: " + chosen.string());
        }
        font_data_.clear();
        has_ttf_font_ = false;
        return;
    }

    has_ttf_font_ = true;
}

void OverlayRenderer::render(ImageBuffer& buffer, float progress) const {
    buffer.validate();
    if (buffer.width != config_.width || buffer.height != config_.height) {
        throw std::invalid_argument("Overlay target dimensions do not match configuration");
    }

    if (logo_.width > 0 && logo_.height > 0) {
        draw_logo(buffer);
    }
    if (!config_.overlay.title.empty() || !config_.overlay.artist.empty()) {
        draw_text_block(buffer);
    }
    if (config_.overlay.progress_bar_enabled) {
        draw_progress_bar(buffer, progress);
    }
}

void OverlayRenderer::draw_logo(ImageBuffer& buffer) const {
    const int margin = config_.overlay.logo_margin;
    int x0 = margin;
    int y0 = margin;

    switch (config_.overlay.logo_position) {
        case OverlayAnchor::TopLeft:
            x0 = margin;
            y0 = margin;
            break;
        case OverlayAnchor::TopCenter:
            x0 = (buffer.width - logo_.width) / 2;
            y0 = margin;
            break;
        case OverlayAnchor::TopRight:
            x0 = buffer.width - logo_.width - margin;
            y0 = margin;
            break;
        case OverlayAnchor::BottomLeft:
            x0 = margin;
            y0 = buffer.height - logo_.height - margin;
            break;
        case OverlayAnchor::BottomCenter:
            x0 = (buffer.width - logo_.width) / 2;
            y0 = buffer.height - logo_.height - margin;
            break;
        case OverlayAnchor::BottomRight:
            x0 = buffer.width - logo_.width - margin;
            y0 = buffer.height - logo_.height - margin;
            break;
        case OverlayAnchor::Center:
            x0 = (buffer.width - logo_.width) / 2;
            y0 = (buffer.height - logo_.height) / 2;
            break;
    }

    const float opacity = config_.overlay.logo_opacity;
    for (int y = 0; y < logo_.height; ++y) {
        for (int x = 0; x < logo_.width; ++x) {
            const auto idx = (static_cast<std::size_t>(y) * static_cast<std::size_t>(logo_.width) +
                              static_cast<std::size_t>(x)) *
                             4;
            const Color pixel{
                logo_.rgba[idx], logo_.rgba[idx + 1], logo_.rgba[idx + 2], logo_.rgba[idx + 3]};
            if (pixel.a > 0) {
                canvas::blend_pixel(buffer, x0 + x, y0 + y, pixel, opacity);
            }
        }
    }
}

void OverlayRenderer::draw_text_block(ImageBuffer& buffer) const {
    stbtt_fontinfo font{};
    if (has_ttf_font_) {
        const int offset = stbtt_GetFontOffsetForIndex(font_data_.data(), 0);
        stbtt_InitFont(&font, font_data_.data(), offset);
    }

    const bool has_title = !config_.overlay.title.empty();
    const bool has_artist = !config_.overlay.artist.empty();
    const int title_h = has_title ? config_.overlay.title_size : 0;
    const int artist_h = has_artist ? config_.overlay.artist_size : 0;
    const int line_spacing =
        (has_title && has_artist) ? std::max(4, config_.overlay.artist_size / 3) : 0;
    const int total_h = title_h + line_spacing + artist_h;

    const int title_w =
        has_title ? measure_text_width(&font, has_ttf_font_, config_.overlay.title, title_h) : 0;
    const int artist_w =
        has_artist ? measure_text_width(&font, has_ttf_font_, config_.overlay.artist, artist_h) : 0;

    const int margin = config_.overlay.text_margin;
    const int bar_offset =
        config_.overlay.progress_bar_enabled ? config_.overlay.progress_bar_height : 0;

    int block_y = margin;
    switch (config_.overlay.text_position) {
        case OverlayAnchor::TopLeft:
        case OverlayAnchor::TopCenter:
        case OverlayAnchor::TopRight:
            block_y = margin + (config_.overlay.progress_bar_position == BarPosition::Top ? bar_offset : 0);
            break;
        case OverlayAnchor::BottomLeft:
        case OverlayAnchor::BottomCenter:
        case OverlayAnchor::BottomRight:
            block_y = buffer.height - total_h - margin -
                      (config_.overlay.progress_bar_position == BarPosition::Bottom ? bar_offset : 0);
            break;
        case OverlayAnchor::Center:
            block_y = (buffer.height - total_h) / 2;
            break;
    }

    auto compute_line_x = [&](int line_w) -> int {
        switch (config_.overlay.text_position) {
            case OverlayAnchor::TopLeft:
            case OverlayAnchor::BottomLeft:
                return margin;
            case OverlayAnchor::TopCenter:
            case OverlayAnchor::BottomCenter:
            case OverlayAnchor::Center:
                return (buffer.width - line_w) / 2;
            case OverlayAnchor::TopRight:
            case OverlayAnchor::BottomRight:
                return buffer.width - line_w - margin;
        }
        return margin;
    };

    const Color shadow_color{0, 0, 0, 175};
    int cur_y = block_y;

    if (has_title) {
        const int tx = compute_line_x(title_w);
        if (config_.overlay.text_shadow) {
            const int off = std::max(1, title_h / 18);
            draw_text_line(
                buffer, &font, has_ttf_font_, config_.overlay.title, tx + off, cur_y + off, title_h, shadow_color);
        }
        draw_text_line(
            buffer, &font, has_ttf_font_, config_.overlay.title, tx, cur_y, title_h, config_.overlay.text_color);
        cur_y += title_h + line_spacing;
    }

    if (has_artist) {
        const int ax = compute_line_x(artist_w);
        if (config_.overlay.text_shadow) {
            const int off = std::max(1, artist_h / 16);
            draw_text_line(
                buffer, &font, has_ttf_font_, config_.overlay.artist, ax + off, cur_y + off, artist_h, shadow_color);
        }
        draw_text_line(
            buffer, &font, has_ttf_font_, config_.overlay.artist, ax, cur_y, artist_h, config_.overlay.artist_color);
    }
}

void OverlayRenderer::draw_progress_bar(ImageBuffer& buffer, float progress) const {
    const float clamped = std::clamp(progress, 0.0f, 1.0f);
    const int bar_h = std::min(buffer.height, config_.overlay.progress_bar_height);
    const int y0 = (config_.overlay.progress_bar_position == BarPosition::Top)
                       ? 0
                       : (buffer.height - bar_h);

    const Color fill_color = config_.overlay.progress_bar_color.value_or(config_.low_color);
    const int filled_w = static_cast<int>(std::lround(static_cast<float>(buffer.width) * clamped));

    for (int y = y0; y < y0 + bar_h; ++y) {
        for (int x = 0; x < buffer.width; ++x) {
            canvas::blend_pixel(buffer, x, y, config_.overlay.progress_bar_bg_color, 1.0f);
            if (x < filled_w) {
                canvas::blend_pixel(buffer, x, y, fill_color, 1.0f);
            }
        }
    }
}

} // namespace asio