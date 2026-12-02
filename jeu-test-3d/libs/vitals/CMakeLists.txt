add_library(game_vitals STATIC
    src/Vitals.cpp
)
add_library(game::vitals ALIAS game_vitals)

target_include_directories(game_vitals PUBLIC
    "${CMAKE_CURRENT_SOURCE_DIR}/include"
)
target_compile_features(game_vitals PUBLIC cxx_std_20)

