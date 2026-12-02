add_library(game_gravity STATIC
    src/GravitySystem.cpp
)
add_library(game::gravity ALIAS game_gravity)

target_include_directories(game_gravity PUBLIC
    "${CMAKE_CURRENT_SOURCE_DIR}/include"
)
target_link_libraries(game_gravity PUBLIC phys3d::phys3d)
target_compile_features(game_gravity PUBLIC cxx_std_20)

