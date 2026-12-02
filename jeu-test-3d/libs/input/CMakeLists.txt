add_library(game_input STATIC
    src/InputManager.cpp
)
add_library(game::input ALIAS game_input)

target_include_directories(game_input PUBLIC
    "${CMAKE_CURRENT_SOURCE_DIR}/include"
)
target_link_libraries(game_input PUBLIC PkgConfig::SDL2)
target_compile_features(game_input PUBLIC cxx_std_20)

