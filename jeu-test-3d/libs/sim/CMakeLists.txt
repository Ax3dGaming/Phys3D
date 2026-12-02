add_library(game_sim STATIC
    src/GameSimulation.cpp
)
add_library(game::sim ALIAS game_sim)

target_include_directories(game_sim PUBLIC
    "${CMAKE_CURRENT_SOURCE_DIR}/include"
)
target_link_libraries(game_sim PUBLIC
    game::gravity
    game::map
    game::player
    game::vitals
    phys3d::phys3d
)
target_compile_features(game_sim PUBLIC cxx_std_20)

