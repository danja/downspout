# Genie: DDSP-based instrument/effect breeder (docs/design.md). Portable core, plus the DPF
# wrapper and UI (instrument mode).

add_library(downspout_genie_core STATIC
    src/genie_adapter.cpp
    src/genie_breeder.cpp
    src/genie_effects.cpp
    src/genie_engine.cpp
    src/genie_fft.cpp
    src/genie_genome.cpp
    src/genie_harmonic_bank.cpp
    src/genie_instrument.cpp
    src/genie_library.cpp
    src/genie_model.cpp
    src/genie_noise_filter.cpp
    src/genie_pitch.cpp
    src/genie_session.cpp
)
target_link_libraries(downspout_genie_core PUBLIC downspout-project-options)
target_include_directories(downspout_genie_core PUBLIC
    "${CMAKE_CURRENT_SOURCE_DIR}/include"
    "${PROJECT_SOURCE_DIR}/third_party/eigen"
)
# nlohmann/json is used only inside the core's .cpp files (model headers, presets, sessions).
target_include_directories(downspout_genie_core PRIVATE
    "${PROJECT_SOURCE_DIR}/third_party/nlohmann"
)

if(DOWNSPOUT_ENABLE_DPF AND DOWNSPOUT_DPF_DIR)
    dpf_add_plugin(genie
        TARGETS ${DOWNSPOUT_DPF_PLUGIN_TARGETS}
        ${DOWNSPOUT_DPF_PLUGIN_ARGS}
        USE_FILE_BROWSER
        FILES_DSP
            src/dpf/GeniePlugin.cpp
        FILES_UI
            src/dpf/GenieUI.cpp
    )
    target_link_libraries(genie-dsp PUBLIC downspout_genie_core)
    target_link_libraries(genie-ui PUBLIC downspout-project-options downspout_genie_core)
    foreach(t genie genie-ui)
        target_include_directories(${t} PUBLIC
            "${CMAKE_CURRENT_SOURCE_DIR}/include"
            "${CMAKE_CURRENT_SOURCE_DIR}/src/dpf"
            "${PROJECT_SOURCE_DIR}/include"
        )
    endforeach()
    # Last-resort model directory for builds without a bundle (the standalone app used for
    # screenshots); a VST3 finds its models in Contents/Resources/models.
    foreach(t genie-dsp genie-ui)
        target_compile_definitions(${t} PRIVATE GENIE_SOURCE_MODEL_DIR="${CMAKE_CURRENT_SOURCE_DIR}/models")
    endforeach()

    install(DIRECTORY "${PROJECT_BINARY_DIR}/bin/genie.vst3"
        DESTINATION "."
        OPTIONAL
    )
    # The DDSP-VST models (Apache-2.0) ship inside the bundle with their licence and provenance.
    install(DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}/models/"
        DESTINATION "genie.vst3/Contents/Resources/models"
        FILES_MATCHING PATTERN "*.gmodel" PATTERN "LICENSE" PATTERN "MANIFEST" PATTERN "README.md"
    )
endif()

if(BUILD_TESTING)
    downspout_add_core_test(downspout_genie_core_tests
        SOURCES tests/genie_core_tests.cpp
        LIBS downspout_genie_core
        INCLUDE_DIRS "${PROJECT_SOURCE_DIR}/third_party/nlohmann"
        DEFINITIONS GENIE_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}")
endif()

# genie_breed: breeding from the command line (docs/design.md, "Breeding from the command line").
add_executable(genie_breed tools/genie_breed.cpp)
target_link_libraries(genie_breed PRIVATE downspout_genie_core)
target_include_directories(genie_breed PRIVATE "${PROJECT_SOURCE_DIR}/third_party/nlohmann")
target_compile_definitions(genie_breed PRIVATE GENIE_SOURCE_MODEL_DIR="${CMAKE_CURRENT_SOURCE_DIR}/models")

if(BUILD_TESTING)
    add_test(NAME genie_breed_cli
        COMMAND ${CMAKE_COMMAND}
            -DTOOL=$<TARGET_FILE:genie_breed>
            -DMODELS=${CMAKE_CURRENT_SOURCE_DIR}/models
            -DWORK=${CMAKE_CURRENT_BINARY_DIR}/genie_breed_test
            -P ${CMAKE_CURRENT_SOURCE_DIR}/tests/genie_breed_test.cmake)
endif()
