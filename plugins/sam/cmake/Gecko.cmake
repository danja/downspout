# The Gecko voice (Geckospeach by Dan Brickley, danbri.org) as a library of its own: the target downspout_gecko. It needs
# neither SAM nor a plugin framework, so another project can include() this file from a Downspout checkout, as Valis does.
# The voice, its networks and its dictionary are built in, from third_party/geckospeach/data.
get_filename_component(GECKO_ROOT "${CMAKE_CURRENT_LIST_DIR}/.." ABSOLUTE)
set(GECKO_DATA "${GECKO_ROOT}/third_party/geckospeach/data")
set(GECKO_EMBEDDED)
foreach(entry "man3.json:kMan3Json" "man3.bin:kMan3Bin" "words.txt:kWords")
    string(REPLACE ":" ";" parts "${entry}")
    list(GET parts 0 file)
    list(GET parts 1 symbol)
    set(out "${CMAKE_CURRENT_BINARY_DIR}/gecko_embed_${symbol}.cpp")
    add_custom_command(OUTPUT "${out}"
        COMMAND "${CMAKE_COMMAND}" -DINPUT=${GECKO_DATA}/${file} -DOUTPUT=${out} -DSYMBOL=${symbol}
                -P "${GECKO_ROOT}/cmake/EmbedFile.cmake"
        DEPENDS "${GECKO_DATA}/${file}" "${GECKO_ROOT}/cmake/EmbedFile.cmake"
        COMMENT "Embedding Geckospeach ${file}"
        VERBATIM)
    list(APPEND GECKO_EMBEDDED "${out}")
endforeach()
# The generated sources are plain byte tables: built apart, without the warning flags.
add_library(downspout_gecko_data STATIC ${GECKO_EMBEDDED})
set_target_properties(downspout_gecko_data PROPERTIES POSITION_INDEPENDENT_CODE ON)

add_library(downspout_gecko STATIC
    ${GECKO_ROOT}/src/gecko_core.cpp
    ${GECKO_ROOT}/src/gecko_model.cpp
    ${GECKO_ROOT}/src/gecko_text.cpp
    ${GECKO_ROOT}/src/gecko_timer.cpp
    ${GECKO_ROOT}/src/gecko_plan.cpp
    ${GECKO_ROOT}/src/gecko_tracks.cpp
    ${GECKO_ROOT}/src/gecko_sing.cpp
)
target_include_directories(downspout_gecko PUBLIC "${GECKO_ROOT}/include")
target_compile_features(downspout_gecko PUBLIC cxx_std_20)
target_link_libraries(downspout_gecko PRIVATE downspout_gecko_data)
set_target_properties(downspout_gecko PROPERTIES POSITION_INDEPENDENT_CODE ON)
