cmake_minimum_required(VERSION 3.27)
project(Yonder VERSION 0.1.0 LANGUAGES CXX)

include(CTest)

set(WYRM_MODULES platform render2d render3d assets audio)
add_subdirectory("${CMAKE_CURRENT_SOURCE_DIR}/../wyrm" "${CMAKE_BINARY_DIR}/wyrm")

add_library(yonder_sim STATIC src/simulation.cpp)
target_compile_features(yonder_sim PUBLIC cxx_std_20)
target_include_directories(yonder_sim PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/src")

add_executable(yonder
    src/main.cpp
    src/sound.cpp
    src/orbit.cpp
    src/glass.cpp
    src/explore.cpp
    src/anomaly.cpp
    src/trade.cpp
    src/living.cpp
)
target_compile_features(yonder PRIVATE cxx_std_20)
target_compile_definitions(yonder PRIVATE
    YONDER_ASSET_DIR=\"${CMAKE_CURRENT_SOURCE_DIR}/assets\"
)
target_link_libraries(yonder PRIVATE
    yonder_sim
    wyrm::platform
    wyrm::render2d
    wyrm::render3d
    wyrm::assets
    wyrm::audio
)

if(MSVC)
    target_compile_options(yonder_sim PRIVATE /W4 /utf-8)
    target_compile_options(yonder PRIVATE /W4 /utf-8)
else()
    target_compile_options(yonder_sim PRIVATE -Wall -Wextra -Wpedantic)
    target_compile_options(yonder PRIVATE -Wall -Wextra -Wpedantic)
endif()

if(BUILD_TESTING)
    add_executable(yonder_behavior_test tests/behavior_test.cpp)
    target_compile_features(yonder_behavior_test PRIVATE cxx_std_20)
    target_link_libraries(yonder_behavior_test PRIVATE yonder_sim)
    add_test(NAME yonder.behavior COMMAND yonder_behavior_test)

    add_executable(yonder_trade_regression_test
        tests/trade_regression_test.cpp
        src/trade.cpp
    )
    target_compile_features(yonder_trade_regression_test PRIVATE cxx_std_20)
    target_link_libraries(yonder_trade_regression_test PRIVATE yonder_sim)
    add_test(NAME yonder.trade_regression COMMAND yonder_trade_regression_test)

    add_executable(yonder_signal_mode_test
        tests/signal_mode_test.cpp
        src/explore.cpp
        src/anomaly.cpp
    )
    target_compile_features(yonder_signal_mode_test PRIVATE cxx_std_20)
    target_include_directories(yonder_signal_mode_test PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src")
    add_test(NAME yonder.signal_mode COMMAND yonder_signal_mode_test)

    add_executable(yonder_living_regression_test tests/living_regression_test.cpp src/living.cpp)
    target_link_libraries(yonder_living_regression_test PRIVATE yonder_sim)
    add_test(NAME yonder.living_regression COMMAND yonder_living_regression_test)

    add_executable(yonder_sound_test
        tests/sound_test.cpp
        src/sound.cpp
        src/explore.cpp
        src/anomaly.cpp
        src/trade.cpp
    )
    target_compile_definitions(yonder_sound_test PRIVATE YONDER_AUDIO_DIR=\"${CMAKE_CURRENT_SOURCE_DIR}/assets/audio\")
    target_link_libraries(yonder_sound_test PRIVATE yonder_sim wyrm::audio)
    add_test(NAME yonder.sound COMMAND yonder_sound_test)
endif()
