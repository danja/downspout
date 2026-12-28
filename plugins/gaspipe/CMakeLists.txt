add_library(downspout_gaspipe_core STATIC
    src/gaspipe_engine.cpp
    src/gaspipe_midimix.cpp
    src/gaspipe_patches.cpp
    src/gaspipe_processor.cpp
    src/gaspipe_reverb.cpp
    src/gaspipe_text.cpp
)
target_link_libraries(downspout_gaspipe_core PUBLIC downspout-project-options)
target_include_directories(downspout_gaspipe_core PUBLIC
    "${CMAKE_CURRENT_SOURCE_DIR}/include"
    "${PROJECT_SOURCE_DIR}/include"
)

if(DOWNSPOUT_ENABLE_DPF AND DOWNSPOUT_DPF_DIR)
    dpf_add_plugin(gaspipe
        TARGETS ${DOWNSPOUT_DPF_PLUGIN_TARGETS}
        ${DOWNSPOUT_DPF_PLUGIN_ARGS}
        FILES_DSP
            src/dpf/GasPipePlugin.cpp
        FILES_UI
            src/dpf/GasPipeUI.cpp
    )
    target_link_libraries(gaspipe-dsp PUBLIC downspout_gaspipe_core)
    target_link_libraries(gaspipe-ui PUBLIC downspout-project-options downspout_gaspipe_core)
    target_include_directories(gaspipe PUBLIC
        "${CMAKE_CURRENT_SOURCE_DIR}/include"
        "${CMAKE_CURRENT_SOURCE_DIR}/src/dpf"
        "${PROJECT_SOURCE_DIR}/include"
    )
    target_include_directories(gaspipe-ui PUBLIC
        "${CMAKE_CURRENT_SOURCE_DIR}/include"
        "${CMAKE_CURRENT_SOURCE_DIR}/src/dpf"
        "${PROJECT_SOURCE_DIR}/include"
    )

    install(DIRECTORY "${PROJECT_BINARY_DIR}/bin/gaspipe.vst3"
        DESTINATION "."
        OPTIONAL
    )
endif()

if(BUILD_TESTING)
    downspout_add_core_test(downspout_gaspipe_core_tests
        SOURCES tests/gaspipe_core_tests.cpp
        LIBS downspout_gaspipe_core)
endif()
