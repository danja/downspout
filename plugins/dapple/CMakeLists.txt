add_library(downspout_dapple_core STATIC
    src/dapple_pattern.cpp
    src/dapple_engine.cpp
)
target_link_libraries(downspout_dapple_core PUBLIC downspout-project-options)
target_include_directories(downspout_dapple_core PUBLIC
    "${CMAKE_CURRENT_SOURCE_DIR}/include"
)

if(DOWNSPOUT_ENABLE_DPF AND DOWNSPOUT_DPF_DIR)
    dpf_add_plugin(dapple
        TARGETS ${DOWNSPOUT_DPF_PLUGIN_TARGETS}
        ${DOWNSPOUT_DPF_PLUGIN_ARGS}
        FILES_DSP
            src/dpf/DapplePlugin.cpp
        FILES_UI
            src/dpf/DappleUI.cpp
    )
    target_link_libraries(dapple-dsp PUBLIC downspout_dapple_core)
    target_link_libraries(dapple-ui PUBLIC downspout-project-options downspout_dapple_core)
    target_include_directories(dapple PUBLIC
        "${CMAKE_CURRENT_SOURCE_DIR}/include"
        "${CMAKE_CURRENT_SOURCE_DIR}/src/dpf"
        "${PROJECT_SOURCE_DIR}/include"
    )
    target_include_directories(dapple-ui PUBLIC
        "${CMAKE_CURRENT_SOURCE_DIR}/include"
        "${CMAKE_CURRENT_SOURCE_DIR}/src/dpf"
        "${PROJECT_SOURCE_DIR}/include"
    )

    install(DIRECTORY "${PROJECT_BINARY_DIR}/bin/dapple.vst3"
        DESTINATION "."
        OPTIONAL
    )
endif()

if(BUILD_TESTING)
    downspout_add_core_test(downspout_dapple_core_tests
        SOURCES tests/dapple_core_tests.cpp
        LIBS downspout_dapple_core)
endif()
