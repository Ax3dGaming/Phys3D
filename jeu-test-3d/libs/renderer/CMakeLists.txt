add_library(game_renderer STATIC
    src/GlLoader.cpp
    src/Renderer.cpp
)
add_library(game::renderer ALIAS game_renderer)

target_include_directories(game_renderer PUBLIC
    "${CMAKE_CURRENT_SOURCE_DIR}/include"
)
target_link_libraries(game_renderer PUBLIC
    game::camera
    phys3d::phys3d
    game_sdl2
    OpenGL::GL
)
target_compile_features(game_renderer PUBLIC cxx_std_20)
