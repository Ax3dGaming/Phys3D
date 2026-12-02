add_library(game_map STATIC
    src/MapData.cpp
)
add_library(game::map ALIAS game_map)

target_include_directories(game_map PUBLIC
    "${CMAKE_CURRENT_SOURCE_DIR}/include"
)
target_include_directories(game_map PRIVATE
    "${CMAKE_SOURCE_DIR}/third_party"
)
target_link_libraries(game_map PUBLIC
    game::gravity
    phys3d::phys3d
)
target_compile_features(game_map PUBLIC cxx_std_20)
