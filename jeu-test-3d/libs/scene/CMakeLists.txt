add_library(game_scene STATIC
    src/ArenaScene.cpp
    src/MultiplayerView.cpp
)
add_library(game::scene ALIAS game_scene)

target_include_directories(game_scene PUBLIC
    "${CMAKE_CURRENT_SOURCE_DIR}/include"
)
target_link_libraries(game_scene PUBLIC
    game::camera
    game::gravity
    game::input
    game::map
    game::player
    game::renderer
    game::sim
    phys3d::phys3d
)
target_compile_features(game_scene PUBLIC cxx_std_20)

