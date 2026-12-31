add_library(downspout_nodal_core STATIC
    src/nodal_engine.cpp
    src/nodal_kits.cpp
    src/nodal_model.cpp
    src/nodal_room.cpp
    src/nodal_text.cpp
)
target_link_libraries(downspout_nodal_core PUBLIC downspout-project-options)
target_include_directories(downspout_nodal_core PUBLIC
    "${CMAKE_CURRENT_SOURCE_DIR}/include"
    "${PROJECT_SOURCE_DIR}/include"
)

if(DOWNSPOUT_ENABLE_DPF AND DOWNSPOUT_DPF_DIR)
    dpf_add_plugin(nodal
        TARGETS ${DOWNSPOUT_DPF_PLUGIN_TARGETS}
        ${DOWNSPOUT_DPF_PLUGIN_ARGS}
        FILES_DSP
            src/dpf/NodalPlugin.cpp
        FILES_UI
            src/dpf/NodalUI.cpp
    )
    target_link_libraries(nodal-dsp PUBLIC downspout_nodal_core)
    target_link_libraries(nodal-ui PUBLIC downspout-project-options downspout_nodal_core)
    target_include_directories(nodal PUBLIC
        "${CMAKE_CURRENT_SOURCE_DIR}/include"
        "${CMAKE_CURRENT_SOURCE_DIR}/src/dpf"
        "${PROJECT_SOURCE_DIR}/include"
    )
    target_include_directories(nodal-ui PUBLIC
        "${CMAKE_CURRENT_SOURCE_DIR}/include"
        "${CMAKE_CURRENT_SOURCE_DIR}/src/dpf"
        "${PROJECT_SOURCE_DIR}/include"
    )

    install(DIRECTORY "${PROJECT_BINARY_DIR}/bin/nodal.vst3"
        DESTINATION "."
        OPTIONAL
    )
endif()

if(BUILD_TESTING)
    downspout_add_core_test(downspout_nodal_core_tests
        SOURCES tests/nodal_core_tests.cpp
        LIBS downspout_nodal_core)
endif()
