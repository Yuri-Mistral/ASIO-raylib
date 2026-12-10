cmake_minimum_required(VERSION 3.20)
project(asio VERSION 0.1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

include(FetchContent)

FetchContent_Declare(
    nlohmann_json
    GIT_REPOSITORY https://github.com/nlohmann/json.git
    GIT_TAG v3.11.3
    GIT_SHALLOW TRUE
)

FetchContent_Declare(
    Catch2
    GIT_REPOSITORY https://github.com/catchorg/Catch2.git
    GIT_TAG v3.7.1
    GIT_SHALLOW TRUE
)

FetchContent_Declare(
    pocketfft
    GIT_REPOSITORY https://gitlab.mpcdf.mpg.de/mtr/pocketfft.git
    GIT_TAG cpp
    GIT_SHALLOW TRUE
)

FetchContent_Declare(
    stb
    GIT_REPOSITORY https://github.com/nothings/stb.git
    GIT_TAG master
    GIT_SHALLOW TRUE
)

FetchContent_MakeAvailable(nlohmann_json Catch2 pocketfft stb)

# Module core
add_library(asio_core STATIC
    src/core/types.cpp
    src/core/config_loader.cpp
)

include(GNUInstallDirs)

target_compile_definitions(asio_core PRIVATE
    ASIO_INSTALL_DATADIR="${CMAKE_INSTALL_FULL_DATADIR}/asio"
)

target_include_directories(asio_core
    PUBLIC
        ${CMAKE_CURRENT_SOURCE_DIR}/include
)

target_link_libraries(asio_core
    PUBLIC
        nlohmann_json::nlohmann_json
)

target_compile_options(asio_core PRIVATE -Wall -Wextra -Wpedantic)

# Module audio
add_library(asio_audio STATIC
    src/audio/audio_loader.cpp
    src/audio/spectrum_analyzer.cpp
)

target_include_directories(asio_audio
    PUBLIC
        ${CMAKE_CURRENT_SOURCE_DIR}/include
)

target_include_directories(asio_audio SYSTEM
    PRIVATE
        ${pocketfft_SOURCE_DIR}
)

target_compile_definitions(asio_audio PRIVATE POCKETFFT_NO_MULTITHREADING)
target_link_libraries(asio_audio PUBLIC asio_core)
target_compile_options(asio_audio PRIVATE -Wall -Wextra -Wpedantic)

# Module render
add_library(asio_render STATIC
    src/render/canvas.cpp
    src/render/circle_renderer.cpp
    src/render/image_writer.cpp
    src/render/line_renderer.cpp
    src/render/overlay_renderer.cpp
    src/render/post_processor.cpp
    src/render/stb_impl.cpp
)

target_include_directories(asio_render
    PUBLIC
        ${CMAKE_CURRENT_SOURCE_DIR}/include
    PRIVATE
        src/render
)

target_include_directories(asio_render SYSTEM PRIVATE
    ${stb_SOURCE_DIR}
)

target_link_libraries(asio_render PUBLIC asio_core)
target_compile_options(asio_render PRIVATE -Wall -Wextra -Wpedantic)

# Module video
add_library(asio_video STATIC
    src/video/video_writer.cpp
)

target_link_libraries(asio_video PUBLIC asio_core)
target_compile_options(asio_video PRIVATE -Wall -Wextra -Wpedantic)

# Module cli
add_library(asio_cli STATIC
    src/cli/cli.cpp
)

target_include_directories(asio_cli
    PUBLIC
        ${CMAKE_CURRENT_SOURCE_DIR}/include
)

target_link_libraries(asio_cli PUBLIC asio_core)
target_compile_options(asio_cli PRIVATE -Wall -Wextra -Wpedantic)

# Exécutable principal
add_executable(asio
    src/main.cpp
)

target_link_libraries(asio PRIVATE asio_core asio_audio asio_render asio_video asio_cli)
target_compile_options(asio PRIVATE -Wall -Wextra -Wpedantic)

# Installation et packaging
include(GNUInstallDirs)

install(TARGETS asio
    RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
)

install(DIRECTORY configs/
    DESTINATION ${CMAKE_INSTALL_DATADIR}/asio/configs
)

install(FILES README.md CHANGELOG.md
    DESTINATION ${CMAKE_INSTALL_DOCDIR}
)

add_custom_target(reinstall
    COMMAND ${CMAKE_COMMAND} --build "${CMAKE_BINARY_DIR}" --target asio -j
    COMMAND ${CMAKE_COMMAND} --install "${CMAKE_BINARY_DIR}" --prefix "${CMAKE_INSTALL_PREFIX}"
    COMMENT "Rebuilding and reinstalling asio"
)

set(CPACK_PACKAGE_NAME "asio")
set(CPACK_PACKAGE_VERSION ${PROJECT_VERSION})
set(CPACK_PACKAGE_DESCRIPTION_SUMMARY "Audio spectrum image orchestrator")
set(CPACK_GENERATOR "TGZ;ZIP")
set(CPACK_INCLUDE_TOPLEVEL_DIRECTORY ON)
include(CPack)

# Tests unitaires
enable_testing()
list(APPEND CMAKE_MODULE_PATH ${catch2_SOURCE_DIR}/extras)
include(CTest)
include(Catch)

add_executable(asio_tests
    tests/test_core.cpp
    tests/test_video.cpp
    tests/test_audio.cpp
    tests/test_render.cpp
    tests/test_cli_config.cpp
    tests/test_integration.cpp
)

target_link_libraries(asio_tests
    PRIVATE
        asio_core
        asio_audio
        asio_render
        asio_video
        asio_cli
        Catch2::Catch2WithMain
)

# Benchmarks
option(ASIO_BUILD_BENCHMARKS "Build performance benchmarks" OFF)

if(ASIO_BUILD_BENCHMARKS)
    add_executable(asio_bench
        benchmarks/bench_pipeline.cpp
    )
    target_link_libraries(asio_bench PRIVATE
        asio_core
        asio_audio
        asio_render
    )
endif()

target_compile_options(asio_tests PRIVATE -Wall -Wextra -Wpedantic)
catch_discover_tests(asio_tests)