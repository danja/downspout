# Builds an LV2 copy of every Downspout plugin's DSP, only so DPF's lv2_ttl_generator can write each
# plugin's metadata (ports, parameter symbols, ranges, units, value labels, state keys) as Turtle.
# The LV2 bundles are not installed or shipped. Driven by scripts/generate-catalog.sh; the repository's own
# build is untouched (it builds VST3 only).
cmake_minimum_required(VERSION 3.22)
project(downspout_catalog C CXX)

get_filename_component(_root "${CMAKE_CURRENT_LIST_DIR}/../.." ABSOLUTE)
set(DOWNSPOUT_ROOT "${_root}" CACHE PATH "Downspout checkout")
set(BUILD_TESTING OFF CACHE BOOL "" FORCE)
add_subdirectory("${DOWNSPOUT_ROOT}" downspout)

function(downspout_catalog_collect dir out)
  get_property(targets DIRECTORY "${dir}" PROPERTY BUILDSYSTEM_TARGETS)
  get_property(subdirs DIRECTORY "${dir}" PROPERTY SUBDIRECTORIES)
  set(found)
  foreach(t IN LISTS targets)
    if(t MATCHES "^(.+)-vst3$")
      set(base "${CMAKE_MATCH_1}")
      if(TARGET "${base}-dsp")
        list(APPEND found "${base}")
      endif()
    endif()
  endforeach()
  foreach(s IN LISTS subdirs)
    downspout_catalog_collect("${s}" sub)
    list(APPEND found ${sub})
  endforeach()
  set(${out} ${found} PARENT_SCOPE)
endfunction()

downspout_catalog_collect("${DOWNSPOUT_ROOT}" plugins)
add_custom_target(catalog_lv2)
foreach(p IN LISTS plugins)
  dpf__build_lv2("${p}" FALSE FALSE "")
  add_dependencies(catalog_lv2 "${p}-lv2")
endforeach()
list(LENGTH plugins n)
message(STATUS "Catalog: ${n} plugins")
