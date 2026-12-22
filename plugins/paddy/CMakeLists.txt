add_library(downspout_paddy_core STATIC src/paddy.cpp)
target_link_libraries(downspout_paddy_core PUBLIC downspout-project-options)
target_include_directories(downspout_paddy_core PUBLIC
    "${CMAKE_CURRENT_SOURCE_DIR}/include"
)

if(DOWNSPOUT_ENABLE_DPF AND DOWNSPOUT_DPF_DIR)
    dpf_add_plugin(paddy
        TARGETS ${DOWNSPOUT_DPF_PLUGIN_TARGETS}
        ${DOWNSPOUT_DPF_PLUGIN_ARGS}
        FILES_DSP
            src/dpf/PaddyPlugin.cpp
        FILES_UI
            src/dpf/PaddyUI.cpp
    )
    target_link_libraries(paddy-dsp PUBLIC downspout_paddy_core)
    target_link_libraries(paddy-ui PUBLIC downspout-project-options downspout_paddy_core)
    foreach(t paddy paddy-ui)
        target_include_directories(${t} PUBLIC
            "${CMAKE_CURRENT_SOURCE_DIR}/include"
            "${CMAKE_CURRENT_SOURCE_DIR}/src/dpf"
            "${PROJECT_SOURCE_DIR}/include"
        )
    endforeach()
    install(DIRECTORY "${PROJECT_BINARY_DIR}/bin/paddy.vst3"
        DESTINATION "."
        OPTIONAL
    )
endif()

if(BUILD_TESTING)
    downspout_add_core_test(downspout_paddy_core_tests
        SOURCES tests/paddy_core_tests.cpp
        LIBS downspout_paddy_core)
endif()
