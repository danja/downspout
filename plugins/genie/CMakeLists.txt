# Genie: DDSP-based instrument/effect breeder. Portable core only for now; the DPF
# wrapper and UI arrive in phase 5 (docs/design.md).

add_library(downspout_genie_core STATIC
    src/genie_adapter.cpp
    src/genie_breeder.cpp
    src/genie_effects.cpp
    src/genie_fft.cpp
    src/genie_genome.cpp
    src/genie_harmonic_bank.cpp
    src/genie_instrument.cpp
    src/genie_library.cpp
    src/genie_model.cpp
    src/genie_noise_filter.cpp
)
target_link_libraries(downspout_genie_core PUBLIC downspout-project-options)
target_include_directories(downspout_genie_core PUBLIC
    "${CMAKE_CURRENT_SOURCE_DIR}/include"
    "${PROJECT_SOURCE_DIR}/third_party/eigen"
)
# nlohmann/json is used only inside genie_model.cpp (header parsing).
target_include_directories(downspout_genie_core PRIVATE
    "${PROJECT_SOURCE_DIR}/third_party/nlohmann"
)

if(BUILD_TESTING)
    downspout_add_core_test(downspout_genie_core_tests
        SOURCES tests/genie_core_tests.cpp
        LIBS downspout_genie_core
        INCLUDE_DIRS "${PROJECT_SOURCE_DIR}/third_party/nlohmann"
        DEFINITIONS GENIE_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}")
endif()
