# Vendored SAM (third_party/sam) is plain C with its own idioms, so it is built
# apart from the Downspout warning flags that downspout-project-options applies.
add_library(downspout_sam_vendor STATIC
    third_party/sam/createtransitions.c
    third_party/sam/debug.c
    third_party/sam/processframes.c
    third_party/sam/reciter.c
    third_party/sam/render.c
    third_party/sam/sam.c
)
target_include_directories(downspout_sam_vendor PUBLIC
    "${CMAKE_CURRENT_SOURCE_DIR}/third_party/sam"
)
set_target_properties(downspout_sam_vendor PROPERTIES POSITION_INDEPENDENT_CODE ON)
if(NOT MSVC)
    target_compile_options(downspout_sam_vendor PRIVATE -w)
endif()

# The Gecko voice, as the library downspout_gecko.
include("${CMAKE_CURRENT_SOURCE_DIR}/cmake/Gecko.cmake")
target_link_libraries(downspout_gecko PRIVATE downspout-project-options)

add_library(downspout_sam_core STATIC
    src/sam_speech.cpp
    src/sam_engine.cpp
    src/sam_mcp_server.cpp
    src/gecko_voices.cpp
)
target_link_libraries(downspout_sam_core PUBLIC downspout-project-options downspout_sam_vendor downspout_gecko pthread)
if(WIN32)
    # cpp-httplib needs the Windows 10 API set and Winsock2 (same as Campione).
    target_compile_definitions(downspout_sam_core PUBLIC _WIN32_WINNT=0x0A00)
    target_link_libraries(downspout_sam_core PUBLIC ws2_32)
endif()
# The MCP server is plain HTTP on loopback: keep SSL out of cpp-httplib.
target_compile_options(downspout_sam_core PRIVATE
    -UCPPHTTPLIB_OPENSSL_SUPPORT
    -UCPPHTTPLIB_WOLFSSL_SUPPORT
    -UCPPHTTPLIB_MBEDTLS_SUPPORT
)
target_include_directories(downspout_sam_core PUBLIC
    "${CMAKE_CURRENT_SOURCE_DIR}/include"
)
set_target_properties(downspout_sam_core PROPERTIES POSITION_INDEPENDENT_CODE ON)

if(DOWNSPOUT_ENABLE_DPF AND DOWNSPOUT_DPF_DIR)
    dpf_add_plugin(sam
        TARGETS ${DOWNSPOUT_DPF_PLUGIN_TARGETS}
        ${DOWNSPOUT_DPF_PLUGIN_ARGS}
        FILES_DSP
            src/dpf/SamPlugin.cpp
        FILES_UI
            src/dpf/SamUI.cpp
    )
    target_link_libraries(sam-dsp PUBLIC downspout_sam_core)
    target_link_libraries(sam-ui PUBLIC downspout_sam_core)
    target_include_directories(sam PUBLIC
        "${CMAKE_CURRENT_SOURCE_DIR}/include"
        "${CMAKE_CURRENT_SOURCE_DIR}/src/dpf"
        "${PROJECT_SOURCE_DIR}/include"
    )
    target_include_directories(sam-ui PUBLIC
        "${CMAKE_CURRENT_SOURCE_DIR}/include"
        "${CMAKE_CURRENT_SOURCE_DIR}/src/dpf"
        "${PROJECT_SOURCE_DIR}/include"
    )

    install(DIRECTORY "${PROJECT_BINARY_DIR}/bin/sam.vst3"
        DESTINATION "."
        OPTIONAL
    )
endif()

if(BUILD_TESTING)
    downspout_add_core_test(downspout_sam_core_tests
        SOURCES tests/sam_core_tests.cpp
        LIBS downspout_sam_core)
    downspout_add_core_test(downspout_sam_gecko_tests
        SOURCES tests/gecko_tests.cpp
        LIBS downspout_sam_core)
    downspout_add_core_test(downspout_sam_gecko_sing_tests
        SOURCES tests/gecko_sing_tests.cpp
        LIBS downspout_gecko)
    downspout_add_core_test(downspout_sam_mcp_tests
        SOURCES tests/sam_mcp_tests.cpp
        LIBS downspout_sam_core)
endif()
