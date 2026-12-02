add_library(game_player STATIC
    src/PlayerController.cpp
)
add_library(game::player ALIAS game_player)

target_include_directories(game_player PUBLIC
    "${CMAKE_CURRENT_SOURCE_DIR}/include"
)
target_link_libraries(game_player PUBLIC
    game::camera
    game::gravity
    game::input
    game::vitals
    phys3d::phys3d
)
target_compile_features(game_player PUBLIC cxx_std_20)

