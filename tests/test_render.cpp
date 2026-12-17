#include "asio/render/canvas.hpp"
#include "asio/render/circle_renderer.hpp"
#include "asio/render/line_renderer.hpp"
#include "asio/render/post_processor.hpp"
#include "asio/render/renderer.hpp"
#include "asio/render/image_writer.hpp"
#include "asio/render/overlay_renderer.hpp"

#include <catch2/catch_test_macros.hpp>
#include <cstddef>
#include <vector>

namespace {

int find_topmost_non_bg_y(const asio::ImageBuffer& buffer, int x, asio::Color bg) {
    for (int y = 0; y < buffer.height; ++y) {
        if (buffer.get_pixel(x, y) != bg) {
            return y;
        }
    }
    return buffer.height;
}

int find_outermost_non_bg_x(const asio::ImageBuffer& buffer, int y, asio::Color bg) {
    for (int x = buffer.width - 1; x >= 0; --x) {
        if (buffer.get_pixel(x, y) != bg) {
            return x;
        }
    }
    return 0;
}

} // namespace

TEST_CASE("Canvas primitives blend and fill stacked bands accurately", "[render][canvas]") {
    const asio::Color bg{0, 0, 0, 255};
    asio::ImageBuffer buf(20, 20, bg);

    // Blend partiel (50 % sur fond noir)
    asio::canvas::blend_pixel(buf, 5, 5, asio::Color{200, 100, 50, 255}, 0.5f);
    const asio::Color blended = buf.get_pixel(5, 5);
    REQUIRE(blended.r == 100);
    REQUIRE(blended.g == 50);
    REQUIRE(blended.b == 25);

    // Remplissage d'une bande verticale entre y=6 et y=14
    std::vector<float> top(20, 6.0f);
    std::vector<float> bot(20, 14.0f);
    const asio::Color fill{0, 200, 100, 255};
    const asio::Color crest{255, 255, 255, 255};
    asio::canvas::fill_stacked_band(buf, top, bot, fill, crest, 2.0f);

    REQUIRE(buf.get_pixel(10, 2) == bg);
    REQUIRE(buf.get_pixel(10, 10) == fill);
    REQUIRE(buf.get_pixel(10, 18) == bg);
}

TEST_CASE("CircleRenderer draws solid stacked radial layers pushed outward by bass",
          "[render][circle]") {
    asio::RenderConfig config;
    config.width = 240;
    config.height = 240;
    config.background_color = asio::Color{10, 10, 15, 255};

    const auto renderer = asio::create_renderer(asio::ShapeType::Circle);
    asio::ImageBuffer buf_quiet(config.width, config.height, config.background_color);
    asio::ImageBuffer buf_boom(config.width, config.height, config.background_color);

    const asio::SpectrumFrame quiet{0.0, 0.1f, 0.4f, 0.4f, std::vector<float>(128, 0.25f), 0.0f};
    const asio::SpectrumFrame boom{0.0, 0.9f, 0.4f, 0.4f, std::vector<float>(128, 0.25f), 0.9f};

    renderer->render(quiet, config, buf_quiet);
    renderer->render(boom, config, buf_boom);

    // Centre plein et coins sur la couleur de fond
    REQUIRE(buf_boom.get_pixel(120, 120) != config.background_color);
    REQUIRE(buf_boom.get_pixel(0, 0) == config.background_color);

    // L'expansion des basses repousse les couches supérieures vers l'extérieur
    const int radius_quiet = find_outermost_non_bg_x(buf_quiet, 120, config.background_color);
    const int radius_boom = find_outermost_non_bg_x(buf_boom, 120, config.background_color);
    REQUIRE(radius_boom > radius_quiet);
}

TEST_CASE("LineRenderer draws solid stacked areas across full width pushed up by bass",
          "[render][line]") {
    asio::RenderConfig config;
    config.width = 240;
    config.height = 160;
    config.background_color = asio::Color{5, 5, 10, 255};

    const auto renderer = asio::create_renderer(asio::ShapeType::Line);
    asio::ImageBuffer buf_quiet(config.width, config.height, config.background_color);
    asio::ImageBuffer buf_boom(config.width, config.height, config.background_color);

    const asio::SpectrumFrame quiet{0.0, 0.1f, 0.4f, 0.4f, std::vector<float>(128, 0.25f), 0.0f};
    const asio::SpectrumFrame boom{0.0, 0.9f, 0.4f, 0.4f, std::vector<float>(128, 0.25f), 0.9f};

    renderer->render(quiet, config, buf_quiet);
    renderer->render(boom, config, buf_boom);

    // Aire pleine sur toute la largeur
    REQUIRE(buf_boom.get_pixel(0, 159) != config.background_color);
    REQUIRE(buf_boom.get_pixel(120, 159) != config.background_color);
    REQUIRE(buf_boom.get_pixel(239, 159) != config.background_color);

    // Une hausse des basses déplace toute la pile d'aires vers le haut
    const int top_quiet = find_topmost_non_bg_y(buf_quiet, 120, config.background_color);
    const int top_boom = find_topmost_non_bg_y(buf_boom, 120, config.background_color);
    REQUIRE(top_boom < top_quiet);
}

TEST_CASE("PostProcessor spreads light only when glow is enabled and reuses buffers safely",
          "[render][glow]") {
    asio::RenderConfig config;
    config.width = 48;
    config.height = 48;
    config.background_color = asio::Color{0, 0, 0, 255};
    config.glow_radius = 4;
    config.glow_intensity = 1.0f;

    SECTION("Glow disabled leaves buffer untouched") {
        config.glow_enabled = false;
        asio::ImageBuffer buffer(config.width, config.height, config.background_color);
        buffer.set_pixel(24, 24, asio::Color{255, 255, 255, 255});

        asio::PostProcessor::apply_glow(buffer, config);
        REQUIRE(buffer.get_pixel(26, 24) == config.background_color);
    }

    SECTION("Glow enabled diffuses brightness to neighboring pixels") {
        config.glow_enabled = true;
        asio::ImageBuffer buffer(config.width, config.height, config.background_color);
        buffer.set_pixel(24, 24, asio::Color{255, 255, 255, 255});

        asio::PostProcessor::apply_glow(buffer, config);
        const asio::Color neighbor = buffer.get_pixel(26, 24);
        REQUIRE(neighbor.r > 0);
        REQUIRE(neighbor.g > 0);
        REQUIRE(neighbor.b > 0);
    }

    SECTION("Reusing PostProcessor across radii and dimensions produces consistent output") {
        config.glow_enabled = true;
        asio::PostProcessor processor;

        asio::ImageBuffer small_buf(32, 32, config.background_color);
        small_buf.set_pixel(16, 16, asio::Color{255, 255, 255, 255});
        config.width = 32;
        config.height = 32;
        config.glow_radius = 2;
        processor.process(small_buf, config);

        // Changement de dimensions et de rayon sur la même instance
        config.width = 48;
        config.height = 48;
        config.glow_radius = 6;

        asio::ImageBuffer reused_buf(48, 48, config.background_color);
        reused_buf.set_pixel(24, 24, asio::Color{255, 255, 255, 255});
        processor.process(reused_buf, config);

        asio::ImageBuffer fresh_buf(48, 48, config.background_color);
        fresh_buf.set_pixel(24, 24, asio::Color{255, 255, 255, 255});
        asio::PostProcessor::apply_glow(fresh_buf, config);

        REQUIRE(reused_buf.pixels == fresh_buf.pixels);
    }
}

TEST_CASE("CircleRenderer applies spikes, rotation_speed and radial gradients", "[render][circle]") {
    asio::RenderConfig base_cfg;
    base_cfg.width = 200;
    base_cfg.height = 200;
    base_cfg.background_color = asio::Color{0, 0, 0, 255};
    base_cfg.line_thickness = 0.0f;

    std::vector<float> varied_bins(128, 0.1f);
    for (std::size_t i = 0; i < varied_bins.size(); i += 3) {
        varied_bins[i] = 0.9f;
    }

    const asio::SpectrumFrame frame_t0{0.0, 0.6f, 0.5f, 0.4f, varied_bins, 0.3f};
    const asio::SpectrumFrame frame_t1{1.0, 0.6f, 0.5f, 0.4f, varied_bins, 0.3f};
    const auto renderer = asio::create_renderer(asio::ShapeType::Circle);

    SECTION("Rotation speed rotates angular geometry over time") {
        asio::RenderConfig rot_cfg = base_cfg;
        rot_cfg.rotation_speed = 1.2f;

        asio::ImageBuffer buf0(200, 200, rot_cfg.background_color);
        asio::ImageBuffer buf1(200, 200, rot_cfg.background_color);
        renderer->render(frame_t0, rot_cfg, buf0);
        renderer->render(frame_t1, rot_cfg, buf1);

        REQUIRE(buf0.pixels != buf1.pixels);
    }

    SECTION("Spikes count changes outer contour") {
        asio::RenderConfig few_spikes = base_cfg;
        few_spikes.low_spikes = 6;
        few_spikes.mid_spikes = 8;
        few_spikes.high_spikes = 10;

        asio::RenderConfig many_spikes = base_cfg;
        many_spikes.low_spikes = 48;
        many_spikes.mid_spikes = 64;
        many_spikes.high_spikes = 80;

        asio::ImageBuffer buf_few(200, 200, base_cfg.background_color);
        asio::ImageBuffer buf_many(200, 200, base_cfg.background_color);
        renderer->render(frame_t0, few_spikes, buf_few);
        renderer->render(frame_t0, many_spikes, buf_many);

        REQUIRE(buf_few.pixels != buf_many.pixels);
    }

    SECTION("Radial gradient interpolates toward end color") {
        asio::RenderConfig grad_cfg = base_cfg;
        grad_cfg.low_color = asio::Color{200, 0, 0, 255};
        grad_cfg.low_color_end = asio::Color{0, 0, 200, 255};
        grad_cfg.gradient_type = asio::GradientType::Radial;

        asio::ImageBuffer buf(200, 200, grad_cfg.background_color);
        renderer->render(frame_t0, grad_cfg, buf);

        const asio::Color center = buf.get_pixel(100, 100);
        REQUIRE(center.r > center.b);
    }
}

TEST_CASE("LineRenderer applies vertical gradient across stacked bands", "[render][line]") {
    asio::RenderConfig config;
    config.width = 160;
    config.height = 160;
    config.background_color = asio::Color{0, 0, 0, 255};
    config.line_thickness = 0.0f;
    config.low_color = asio::Color{220, 20, 20, 255};
    config.low_color_end = asio::Color{20, 20, 220, 255};
    config.gradient_type = asio::GradientType::Vertical;

    const auto renderer = asio::create_renderer(asio::ShapeType::Line);
    const asio::SpectrumFrame frame{0.0, 0.9f, 0.2f, 0.2f, std::vector<float>(128, 0.5f), 0.5f};

    asio::ImageBuffer buf(config.width, config.height, config.background_color);
    renderer->render(frame, config, buf);

    const asio::Color bottom_px = buf.get_pixel(80, 158);
    const asio::Color upper_low_px = buf.get_pixel(80, 128);
    REQUIRE(bottom_px.r > bottom_px.b);
    REQUIRE(upper_low_px.b > bottom_px.b);
}

TEST_CASE("OverlayRenderer draws progress bar, text and logo", "[render][overlay]") {
    asio::RenderConfig config;
    config.width = 240;
    config.height = 160;
    config.background_color = asio::Color{0, 0, 0, 255};

    SECTION("Progress bar fills proportionally to playback progress") {
        config.overlay.progress_bar_enabled = true;
        config.overlay.progress_bar_position = asio::BarPosition::Bottom;
        config.overlay.progress_bar_height = 4;
        config.overlay.progress_bar_color = asio::Color{255, 0, 0, 255};
        config.overlay.progress_bar_bg_color = asio::Color{40, 40, 40, 255};

        asio::OverlayRenderer overlay(config);
        asio::ImageBuffer buf(config.width, config.height, config.background_color);
        overlay.render(buf, 0.5f);

        // Moitié gauche remplie en rouge, moitié droite sur la couleur de piste
        const asio::Color left_px = buf.get_pixel(60, 158);
        const asio::Color right_px = buf.get_pixel(180, 158);
        REQUIRE(left_px.r > 200);
        REQUIRE(left_px.g == 0);
        REQUIRE(right_px.r == right_px.g);
        REQUIRE(right_px.r > 0);
    }

    SECTION("Title and artist text modify pixels near configured anchor") {
        config.overlay.title = "TRACK";
        config.overlay.artist = "ARTIST";
        config.overlay.text_position = asio::OverlayAnchor::BottomLeft;
        config.overlay.text_margin = 16;
        config.overlay.title_size = 24;
        config.overlay.artist_size = 16;

        asio::OverlayRenderer overlay(config);
        asio::ImageBuffer buf(config.width, config.height, config.background_color);
        const auto untouched = buf.pixels;
        overlay.render(buf, 0.0f);

        REQUIRE(buf.pixels != untouched);
    }

    SECTION("Logo image is loaded, resized and blended at anchor") {
        const auto tmp_logo = std::filesystem::temp_directory_path() / "asio_test_logo.png";
        asio::ImageBuffer logo_src(16, 16, asio::Color{0, 255, 0, 255});
        asio::ImageWriter::write(tmp_logo, logo_src);

        config.overlay.logo_path = tmp_logo.string();
        config.overlay.logo_position = asio::OverlayAnchor::Center;
        config.overlay.logo_size = 20;
        config.overlay.logo_opacity = 1.0f;

        asio::OverlayRenderer overlay(config);
        asio::ImageBuffer buf(config.width, config.height, config.background_color);
        overlay.render(buf, 0.0f);

        std::filesystem::remove(tmp_logo);

        const asio::Color center_px = buf.get_pixel(config.width / 2, config.height / 2);
        REQUIRE(center_px.g > 200);
        REQUIRE(center_px.r == 0);
    }
}