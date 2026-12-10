#include "asio/audio/audio_loader.hpp"
#include "asio/audio/spectrum_analyzer.hpp"
#include "asio/cli/cli.hpp"
#include "asio/core/config_loader.hpp"
#include "asio/render/image_writer.hpp"
#include "asio/render/post_processor.hpp"
#include "asio/render/renderer.hpp"
#include "asio/video/video_writer.hpp"
#include "asio/render/overlay_renderer.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <exception>
#include <iomanip>
#include <iostream>
#include <stdexcept>

int main(int argc, char* argv[]) {
    try {
        const auto parsed = asio::CliParser::parse(argc, argv);
        if (parsed.help_requested) {
            std::cout << asio::CliParser::usage();
            return 0;
        }

        const auto& opts = parsed.options;
        asio::RenderConfig config = opts.config_path
                                        ? asio::ConfigLoader::load_from_file(*opts.config_path)
                                        : asio::RenderConfig{};

        if (opts.shape_override) {
            config.shape = *opts.shape_override;
        }
        if (opts.disable_glow) {
            config.glow_enabled = false;
        }
        if (opts.title) {
            config.overlay.title = *opts.title;
        }
        if (opts.artist) {
            config.overlay.artist = *opts.artist;
        }
        if (opts.logo_path) {
            config.overlay.logo_path = opts.logo_path->string();
        }
        if (opts.font_path) {
            config.overlay.font_path = opts.font_path->string();
        }
        if (opts.progress_bar) {
            config.overlay.progress_bar_enabled = true;
        }
        if (opts.draft) {
            auto halve_even = [](int dim) -> int { return std::max(2, (dim / 4) * 2); };
            config.width = halve_even(config.width);
            config.height = halve_even(config.height);
            config.line_thickness = std::max(1.0f, config.line_thickness * 0.5f);
            config.glow_enabled = false;

            config.overlay.title_size = std::max(8, config.overlay.title_size / 2);
            config.overlay.artist_size = std::max(6, config.overlay.artist_size / 2);
            config.overlay.text_margin /= 2;
            config.overlay.logo_size = std::max(8, config.overlay.logo_size / 2);
            config.overlay.logo_margin /= 2;
            config.overlay.progress_bar_height =
                std::max(2, config.overlay.progress_bar_height / 2);
        }
        asio::ConfigLoader::validate(config);

        using Clock = std::chrono::steady_clock;
        const auto t_start = Clock::now();

        // 1. Décodage audio
        const auto t_audio_0 = Clock::now();
        const asio::AudioData audio = asio::AudioLoader::load(opts.input_audio);
        const auto t_audio_1 = Clock::now();

        // 2. Analyse fréquentielle (FFT)
        const auto t_fft_0 = Clock::now();
        const auto frames = asio::SpectrumAnalyzer::analyze(audio, config);
        const auto t_fft_1 = Clock::now();

        const auto renderer = asio::create_renderer(config.shape);
        asio::ImageBuffer buffer(config.width, config.height, config.background_color);
        asio::PostProcessor post_processor;
        asio::OverlayRenderer overlay_renderer(config);
        post_processor.process(buffer, config);

        // 3a. Export d'une image fixe
        if (opts.single_frame) {
            std::size_t target_idx = frames.size() / 2;
            if (opts.frame_index) {
                if (*opts.frame_index >= frames.size()) {
                    throw std::out_of_range("Frame index exceeds total frame count");
                }
                target_idx = *opts.frame_index;
            } else if (opts.timestamp_sec) {
                const double duration_sec = static_cast<double>(audio.samples.size()) /
                                            static_cast<double>(audio.sample_rate);
                if (*opts.timestamp_sec > duration_sec) {
                    throw std::out_of_range("Timestamp exceeds audio duration");
                }
                const auto computed = static_cast<std::size_t>(
                    std::floor(*opts.timestamp_sec * static_cast<double>(config.fps)));
                target_idx = std::min(frames.size() - 1, computed);
            }

            const float progress =
             (frames.size() > 1)
                 ? static_cast<float>(target_idx) / static_cast<float>(frames.size() - 1)
                 : 1.0f;

            const auto t0 = Clock::now();
            renderer->render(frames[target_idx], config, buffer);
            const auto t1 = Clock::now();
            post_processor.process(buffer, config);
            overlay_renderer.render(buffer, progress);
            const auto t2 = Clock::now();
            asio::ImageWriter::write(opts.output_path, buffer);
            const auto t3 = Clock::now();

            const double audio_ms =
                std::chrono::duration<double, std::milli>(t_audio_1 - t_audio_0).count();
            const double fft_ms =
                std::chrono::duration<double, std::milli>(t_fft_1 - t_fft_0).count();
            const double render_ms = std::chrono::duration<double, std::milli>(t1 - t0).count();
            const double glow_ms = std::chrono::duration<double, std::milli>(t2 - t1).count();
            const double write_ms = std::chrono::duration<double, std::milli>(t3 - t2).count();
            const double total_ms = std::chrono::duration<double, std::milli>(t3 - t_start).count();

            std::cout << std::fixed << std::setprecision(2) << "Exported "
                      << opts.output_path.string() << " (frame " << target_idx << "/"
                      << frames.size() << " @ " << frames[target_idx].timestamp << "s, "
                      << config.width << "x" << config.height << ")\n"
                      << "  Audio decode : " << audio_ms << " ms\n"
                      << "  FFT analysis : " << fft_ms << " ms\n"
                      << "  Shape render : " << render_ms << " ms\n"
                      << "  Glow effect  : " << glow_ms << " ms\n"
                      << "  Image write  : " << write_ms << " ms\n"
                      << "  Total        : " << total_ms << " ms\n";
            return 0;
        }

        // 3b. Rendu et encodage vidéo complet
        asio::VideoWriter writer(opts.output_path, config.width, config.height, config.fps,
                                 opts.input_audio);

        double render_ms = 0.0;
        double glow_ms = 0.0;
        double overlay_ms = 0.0;
        double encode_ms = 0.0;

        const float denom =
            (frames.size() > 1) ? static_cast<float>(frames.size() - 1) : 1.0f;

        for (std::size_t i = 0; i < frames.size(); ++i) {
            const float progress =
                (frames.size() > 1) ? static_cast<float>(i) / denom : 1.0f;

            const auto t0 = Clock::now();
            renderer->render(frames[i], config, buffer);
            const auto t1 = Clock::now();
            post_processor.process(buffer, config);
            const auto t2 = Clock::now();
            overlay_renderer.render(buffer, progress);
            const auto t3 = Clock::now();
            writer.write_frame(buffer);
            const auto t4 = Clock::now();

            render_ms += std::chrono::duration<double, std::milli>(t1 - t0).count();
            glow_ms += std::chrono::duration<double, std::milli>(t2 - t1).count();
            overlay_ms += std::chrono::duration<double, std::milli>(t3 - t2).count();
            encode_ms += std::chrono::duration<double, std::milli>(t4 - t3).count();
        }
        writer.close();
        const auto t_render_1 = Clock::now();

        const double audio_ms =
            std::chrono::duration<double, std::milli>(t_audio_1 - t_audio_0).count();
        const double fft_ms = std::chrono::duration<double, std::milli>(t_fft_1 - t_fft_0).count();
        const double total_ms =
            std::chrono::duration<double, std::milli>(t_render_1 - t_start).count();
        const double video_sec =
            static_cast<double>(frames.size()) / static_cast<double>(config.fps);
        const double realtime_ratio = (total_ms > 0.0) ? (video_sec * 1000.0) / total_ms : 0.0;

        std::cout << std::fixed << std::setprecision(2) << "Exported " << opts.output_path.string()
                  << " (" << frames.size() << " frames, " << config.width << "x" << config.height
                  << " @ " << config.fps << " fps)\n"
                  << "  Audio decode : " << audio_ms << " ms\n"
                  << "  FFT analysis : " << fft_ms << " ms\n"
                  << "  Shape render : " << render_ms << " ms\n"
                  << "  Glow effect  : " << glow_ms << " ms\n"
                  << "  Overlay      : " << overlay_ms << " ms\n"
                  << "  Video encode : " << encode_ms << " ms\n"
                  << "  Total        : " << total_ms << " ms (" << realtime_ratio
                  << "x realtime)\n";

        return 0;
    } catch (const std::exception& e) {
        std::cerr << "Error: " << e.what() << '\n';
        return 1;
    }
}