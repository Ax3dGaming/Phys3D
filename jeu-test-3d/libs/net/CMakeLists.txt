add_library(game_net STATIC
    src/NetProtocol.cpp
    src/LanDiscovery.cpp
    src/ClientPrediction.cpp
    src/NetSession.cpp
)
add_library(game::net ALIAS game_net)

target_include_directories(game_net PUBLIC
    "${CMAKE_CURRENT_SOURCE_DIR}/include"
)
target_link_libraries(game_net PUBLIC
    game::sim
    game::map
    enet
)
target_compile_features(game_net PUBLIC cxx_std_20)

