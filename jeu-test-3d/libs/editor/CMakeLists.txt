add_library(game_editor STATIC
    src/MapEditor.cpp
)
add_library(game::editor ALIAS game_editor)

target_include_directories(game_editor PUBLIC
    "${CMAKE_CURRENT_SOURCE_DIR}/include"
)
target_link_libraries(game_editor PUBLIC
    game::camera
    game::gravity
    game::map
    game::renderer
    imgui_sdl2_gl3
    PkgConfig::SDL2
    phys3d::phys3d
)
target_compile_features(game_editor PUBLIC cxx_std_20)

