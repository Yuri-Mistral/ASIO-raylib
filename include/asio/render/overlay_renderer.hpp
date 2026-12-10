#pragma once

#include "asio/core/types.hpp"

#include <cstdint>
#include <string>
#include <vector>

namespace asio {

class OverlayRenderer {
public:
    explicit OverlayRenderer(const RenderConfig& config);

    void render(ImageBuffer& buffer, float progress) const;

private:
    struct CachedLogo {
        int width = 0;
        int height = 0;
        std::vector<uint8_t> rgba;
    };

    RenderConfig config_;
    CachedLogo logo_;
    std::vector<uint8_t> font_data_;
    bool has_ttf_font_ = false;

    void load_logo();
    void load_font();
    void draw_logo(ImageBuffer& buffer) const;
    void draw_text_block(ImageBuffer& buffer) const;
    void draw_progress_bar(ImageBuffer& buffer, float progress) const;
};

} // namespace asio