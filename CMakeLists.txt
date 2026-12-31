cmake_minimum_required(VERSION 3.20)

project(downspout VERSION 0.1.0 LANGUAGES C CXX)

include(CTest)
include(cmake/DownspoutTests.cmake)

# Single-file public-domain Vorbis decoder used by Fontana for SF3 samples.
add_library(downspout_stb_vorbis STATIC third_party/stb_vorbis/stb_vorbis.c)
target_include_directories(downspout_stb_vorbis PUBLIC "${PROJECT_SOURCE_DIR}/third_party/stb_vorbis")
if(MSVC)
    target_compile_options(downspout_stb_vorbis PRIVATE /W0)
else()
    target_compile_options(downspout_stb_vorbis PRIVATE -w)
endif()

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS ON)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)

option(DOWNSPOUT_BUILD_BUBBLES "Configure the Bubbles water sound generator target" ON)
option(DOWNSPOUT_BUILD_GATER "Configure the Gater MIDI-controlled switcher target" ON)
option(DOWNSPOUT_BUILD_BASSGEN "Configure the bassgen port target" ON)
option(DOWNSPOUT_BUILD_PMIX "Configure the p-mix port target" ON)
option(DOWNSPOUT_BUILD_EMIX "Configure the e-mix port target" ON)
option(DOWNSPOUT_BUILD_MMIX "Configure the m-mix MIDI target" ON)
option(DOWNSPOUT_BUILD_TMIX "Configure the t-mix eight-input mixer target" ON)
option(DOWNSPOUT_BUILD_MIXGEN "Configure the Mixgen automatic producer target" ON)
option(DOWNSPOUT_BUILD_LOOPDELAY "Configure the Loopdelay stereo delay/looper target" ON)
option(DOWNSPOUT_BUILD_LIGHTVERB "Configure the Lightverb low-CPU reverb target" ON)
option(DOWNSPOUT_BUILD_MELGEN "Configure the melgen MIDI melody target" ON)
option(DOWNSPOUT_BUILD_RIFT "Configure the rift original effect target" ON)
option(DOWNSPOUT_BUILD_ORCHID "Configure the orchid voiced freeze effect target" ON)
option(DOWNSPOUT_BUILD_AMBO "Configure the ambo original ambient effect target" ON)
option(DOWNSPOUT_BUILD_DRUMGEN "Configure the drumgen port target" ON)
option(DOWNSPOUT_BUILD_DRUMKIT "Configure the drumkit port target" ON)
option(DOWNSPOUT_BUILD_SYRINX "Configure the Syrinx birdsong synthesis target" ON)
option(DOWNSPOUT_BUILD_CADENCE "Configure the cadence port target" ON)
option(DOWNSPOUT_BUILD_ARPGEN "Configure the arpgen MIDI arpeggiator target" ON)
option(DOWNSPOUT_BUILD_COUNTERPOINTER "Configure the counterpointer MIDI target" ON)
option(DOWNSPOUT_BUILD_SIDECAR "Configure the Sidecar AI phrase target" ON)
option(DOWNSPOUT_BUILD_AI_COORDINATOR "Configure the local AI coordinator tool target" ON)
option(DOWNSPOUT_BUILD_GREMLIN "Configure the gremlin port target" ON)
option(DOWNSPOUT_BUILD_GREMLIN_DRIVER "Configure the gremlin-driver port target" ON)
option(DOWNSPOUT_BUILD_GROUND "Configure the ground original MIDI target" ON)
option(DOWNSPOUT_BUILD_FLOOZY "Configure the floozy port target" ON)
option(DOWNSPOUT_BUILD_BASILICO "Configure the basilico bass instrument target" ON)
option(DOWNSPOUT_BUILD_CANTICLE "Configure the canticle polyphonic instrument target" ON)
option(DOWNSPOUT_BUILD_MOKA "Configure the moka modal hit-object instrument target" ON)
option(DOWNSPOUT_BUILD_LUMA "Configure the luma Launchpad performance target" ON)
option(DOWNSPOUT_BUILD_PAUNCHLAD "Configure the PaunchLad Launchpad dub effect target" ON)
option(DOWNSPOUT_BUILD_LIFEFORM "Configure the Lifeform Launchpad Game of Life MIDI target" ON)
option(DOWNSPOUT_BUILD_XOXOLO "Configure the Xoxolo MIDI drum pattern target" ON)
option(DOWNSPOUT_BUILD_TUNEY_VST "Configure the Tuney VST text-to-music instrument target" ON)
option(DOWNSPOUT_BUILD_HARMONIC_ATLAS "Configure the Harmonic Atlas harmony generator target" ON)
option(DOWNSPOUT_BUILD_CONDUCTOR "Configure the Conductor form generator target" ON)
option(DOWNSPOUT_BUILD_DRIFT "Configure the Drift MIDI modulator target" ON)
option(DOWNSPOUT_BUILD_MNEMOSYNE "Configure the Mnemosyne motif processor target" ON)
option(DOWNSPOUT_BUILD_POLYMETER "Configure the Polymeter rhythm generator target" ON)
option(DOWNSPOUT_BUILD_ORACLE "Configure the Oracle listener/response target" ON)
option(DOWNSPOUT_BUILD_MOSAIC "Configure the Mosaic sampler target" ON)
option(DOWNSPOUT_BUILD_RESONANCE_GARDEN "Configure the Resonance Garden effect target" ON)
option(DOWNSPOUT_BUILD_ORBIT "Configure the Orbit spatial effect target" ON)
option(DOWNSPOUT_BUILD_GUARDIAN "Configure the Guardian safety effect target" ON)
option(DOWNSPOUT_BUILD_MIDISCRIBE "Configure the Midiscribe MIDI capture target" ON)
option(DOWNSPOUT_BUILD_POLYSCRIBE "Configure the Polyscribe polyphonic audio-to-MIDI target" ON)
option(DOWNSPOUT_BUILD_SPLAY "Configure the Splay stereo matrix target" ON)
option(DOWNSPOUT_BUILD_GATE "Configure the Gate noise-gate target" ON)
option(DOWNSPOUT_BUILD_TILT "Configure the Tilt master-bus tone control target" ON)
option(DOWNSPOUT_BUILD_CAMPIONE "Configure the Campione sampler target" ON)
option(DOWNSPOUT_BUILD_FONTANA "Configure the Fontana SoundFont player and slice sampler target" ON)
option(DOWNSPOUT_BUILD_BASSOPS "Configure the Bassops ducker/MS-EQ effect target" ON)
option(DOWNSPOUT_BUILD_DAMIANO "Configure the Damiano stereo distortion target" ON)
option(DOWNSPOUT_BUILD_CHIPPER "Configure the Chipper lo-fi bit-crush target" ON)
option(DOWNSPOUT_BUILD_SKREAM "Configure the Skream scream filter target" ON)
option(DOWNSPOUT_BUILD_WORMS "Configure the ToneWorm Tonnetz MIDI generator target" ON)
option(DOWNSPOUT_BUILD_MAGNETO "Configure the magneto engine sound generator target" ON)
option(DOWNSPOUT_BUILD_THUMPER "Configure the Thumper kick drum generator target" ON)
option(DOWNSPOUT_BUILD_SNATCH "Configure the Snatch snare drum generator target" ON)
option(DOWNSPOUT_BUILD_TOPS "Configure the Tops hi-hat/cymbal generator target" ON)
option(DOWNSPOUT_BUILD_CLATTER "Configure the Clatter General MIDI percussion generator target" ON)
option(DOWNSPOUT_BUILD_GASPIPE "Configure the GasPipe physical modelling instrument target" ON)
option(DOWNSPOUT_BUILD_NODAL "Configure the Nodal physical modelling drum kit target" ON)
option(DOWNSPOUT_BUILD_SPENSE "Configure the Spense stereo phase disperser target" ON)
option(DOWNSPOUT_BUILD_HEAVYVERB "Configure the HeavyVerb master-bus reverb target" ON)
option(DOWNSPOUT_BUILD_INTERLEAVER "Configure the Interleaver two-input interleaving effect target" ON)
option(DOWNSPOUT_BUILD_GHOST "Configure the ghost audio-triggered MIDI target" ON)
option(DOWNSPOUT_BUILD_SPLIFF "Configure the spliff transient processor target" ON)
option(DOWNSPOUT_BUILD_HELTERSKELTER "Configure the helterskelter auto-wah target" ON)
option(DOWNSPOUT_BUILD_TREATMENT "Configure the Treatment acoustic-panel target" ON)
option(DOWNSPOUT_BUILD_VOXMOD "Configure the Voxmod vocoder/ring-mod target" ON)
option(DOWNSPOUT_BUILD_SINEVOX "Configure the Sinevox formant vocoder / sine-wave-speech target" ON)
option(DOWNSPOUT_BUILD_TRAJECTORY "Configure the Trajectory polygon-bounce synthesizer target" ON)
option(DOWNSPOUT_BUILD_FATHOM "Configure the Fathom drone synthesizer target" ON)
option(DOWNSPOUT_BUILD_QUNE "Configure the Qune pitch quantiser target" ON)
option(DOWNSPOUT_BUILD_PRISM "Configure the Prism banded spectral delay target" ON)
option(DOWNSPOUT_BUILD_MOUTH "Configure the Mouth vowel formant filter target" ON)
option(DOWNSPOUT_BUILD_SIEVE "Configure the Sieve spectral sieve target" ON)
option(DOWNSPOUT_BUILD_ZMORPH "Configure the Zmorph z-plane morph filter target" ON)
option(DOWNSPOUT_BUILD_SCOPE "Configure the Scope meter/spectrum target" ON)
option(DOWNSPOUT_BUILD_BEARDS "Configure the Beards granular texture processor target" ON)
option(DOWNSPOUT_BUILD_PRIMEFOLD "Configure the primefold prime-harmonic shifter target" ON)
option(DOWNSPOUT_BUILD_QUEFRENCY "Configure the quefrency cepstral shifter target" ON)
option(DOWNSPOUT_BUILD_KEYFRAME "Configure the keyframe extrema time-stretch target" ON)
option(DOWNSPOUT_BUILD_PLANK "Configure the Plank string synth instrument target" ON)
option(DOWNSPOUT_BUILD_PADSEQ "Configure the PadSeq paged Launchpad step sequencer target" ON)
option(DOWNSPOUT_BUILD_PRATT "Configure the Pratt number-theoretic synth and filter target" ON)
option(DOWNSPOUT_BUILD_RETUNE "Configure the Retune Scala microtuning MIDI effect target" ON)
option(DOWNSPOUT_BUILD_SPROUT "Configure the Sprout L-system MIDI generator target" ON)
option(DOWNSPOUT_BUILD_MARKOV "Configure the Markov melody generator target" ON)
option(DOWNSPOUT_BUILD_MELEVOLVE "Configure the Melevolve evolutionary MIDI generator target" ON)
option(DOWNSPOUT_BUILD_GRIST "Configure the Grist granular grain-delay effect target" ON)
option(DOWNSPOUT_BUILD_SAM "Configure the Sam speech synthesiser (Software Automatic Mouth) target" ON)
option(DOWNSPOUT_BUILD_LADDER "Configure the Ladder four-pole low-pass filter target" ON)
option(DOWNSPOUT_BUILD_GLUE "Configure the Glue bus compressor target" ON)
option(DOWNSPOUT_BUILD_OCTET "Configure the Octet eight-band equalizer target" ON)
option(DOWNSPOUT_BUILD_TRIO "Configure the Trio three-band dynamics target" ON)
option(DOWNSPOUT_BUILD_INFRA "Configure the Infra beat-locked LFO and stereo VCA target" ON)
option(DOWNSPOUT_BUILD_SPINDOWN "Configure the Spindown tape-stop effect target" ON)
option(DOWNSPOUT_BUILD_WHEELHOUSE "Configure the Wheelhouse tonewheel organ target" ON)
option(DOWNSPOUT_BUILD_WHIRLIGIG "Configure the Whirligig rotary speaker target" ON)
option(DOWNSPOUT_BUILD_CHORALE "Configure the Chorale chorus target" ON)
option(DOWNSPOUT_BUILD_SILKEN "Configure the Silken vocal strip target" ON)
option(DOWNSPOUT_BUILD_FRESCO "Configure the Fresco spectrogram painter target" ON)
option(DOWNSPOUT_BUILD_STRATA "Configure the Strata wavetable synthesizer target" ON)
option(DOWNSPOUT_BUILD_QUARTET "Configure the Quartet four-operator FM synthesizer target" ON)
option(DOWNSPOUT_BUILD_MONOCHORD "Configure the Monochord waveguide string target" ON)
option(DOWNSPOUT_BUILD_NAM "Configure the NAM Neural Amp Modeler player target" ON)
option(DOWNSPOUT_BUILD_GENIE "Configure the Genie DDSP instrument breeder target" ON)
option(DOWNSPOUT_BUILD_DAPPLE "Configure the Dapple reaction-diffusion synthesiser target" ON)
option(DOWNSPOUT_BUILD_PADDY "Configure the Paddy modal bell instrument" ON)
option(DOWNSPOUT_BUILD_BORE "Configure the Bore lip-reed instrument target" ON)
option(DOWNSPOUT_BUILD_BOX "Configure the Box wooden-body resonator target" ON)
option(DOWNSPOUT_BUILD_ENERGISE "Configure the Energise drum-break re-quantisation target" ON)
option(DOWNSPOUT_ENABLE_DPF "Enable DPF-based plugin wrapper targets" ON)
option(DOWNSPOUT_BUILD_SCREENSHOT_APPS "Build DPF standalone apps for documentation screenshots" OFF)

set(DOWNSPOUT_DPF_PLUGIN_TARGETS vst3)
set(DOWNSPOUT_DPF_PLUGIN_ARGS)
if(DOWNSPOUT_BUILD_SCREENSHOT_APPS)
    list(APPEND DOWNSPOUT_DPF_PLUGIN_TARGETS jack)
    list(APPEND DOWNSPOUT_DPF_PLUGIN_ARGS SKIP_NATIVE_AUDIO_FALLBACK)
endif()

list(APPEND CMAKE_MODULE_PATH "${CMAKE_CURRENT_SOURCE_DIR}/cmake")

add_library(downspout-project-options INTERFACE)
target_include_directories(downspout-project-options INTERFACE
    "${CMAKE_CURRENT_SOURCE_DIR}/include"
)
target_compile_features(downspout-project-options INTERFACE cxx_std_20)

# Warnings on Downspout's own targets (DPF and other vendored code do not link
# this target, so they are unaffected). Not -Werror by default: set
# DOWNSPOUT_WARNINGS_AS_ERRORS=ON to make a new warning fail the build.
option(DOWNSPOUT_WARNINGS_AS_ERRORS "Treat warnings in Downspout targets as errors" OFF)
if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
    target_compile_options(downspout-project-options INTERFACE -Wall -Wextra)
    if(DOWNSPOUT_WARNINGS_AS_ERRORS)
        target_compile_options(downspout-project-options INTERFACE -Werror)
    endif()
endif()
# GCC 12 and 13 report bogus -Warray-bounds from inside libstdc++'s std::sort on
# the small fixed-size arrays used for chords and phrase steps (indices such as
# [9, 192153584101141163] against a 1-element object). The element counts are
# bounded by construction, so silence it rather than contort the call sites.
if(CMAKE_CXX_COMPILER_ID STREQUAL "GNU" AND CMAKE_CXX_COMPILER_VERSION VERSION_LESS 14)
    target_compile_options(downspout-project-options INTERFACE -Wno-array-bounds)
endif()

set(DOWNSPOUT_DPF_DIR "")
if(DEFINED DPF_ROOT AND EXISTS "${DPF_ROOT}/CMakeLists.txt")
    set(DOWNSPOUT_DPF_DIR "${DPF_ROOT}")
elseif(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/third_party/DPF/CMakeLists.txt")
    set(DOWNSPOUT_DPF_DIR "${CMAKE_CURRENT_SOURCE_DIR}/third_party/DPF")
endif()

if(DOWNSPOUT_ENABLE_DPF AND DOWNSPOUT_DPF_DIR)
    set(DPF_EXAMPLES OFF CACHE BOOL "" FORCE)
    add_subdirectory("${DOWNSPOUT_DPF_DIR}" third_party/DPF)
endif()

# VelociLoops: REX2 support for Campione. Not vendored; discovered from a
# caller-supplied path or the sibling checkout at ~/github/VelociLoops.
set(DOWNSPOUT_VELOCILOOPS_DIR "" CACHE PATH "Path to VelociLoops source tree (enables REX2 in Campione)")
if(NOT DOWNSPOUT_VELOCILOOPS_DIR AND EXISTS "$ENV{HOME}/github/VelociLoops/CMakeLists.txt")
    set(DOWNSPOUT_VELOCILOOPS_DIR "$ENV{HOME}/github/VelociLoops")
endif()
if(DOWNSPOUT_VELOCILOOPS_DIR AND EXISTS "${DOWNSPOUT_VELOCILOOPS_DIR}/CMakeLists.txt")
    set(VELOCILOOPS_ENABLE_SHARED  OFF CACHE BOOL "" FORCE)
    set(VELOCILOOPS_ENABLE_TESTING OFF CACHE BOOL "" FORCE)
    set(VELOCILOOPS_ENABLE_DEMO    OFF CACHE BOOL "" FORCE)
    add_subdirectory("${DOWNSPOUT_VELOCILOOPS_DIR}" third_party/VelociLoops EXCLUDE_FROM_ALL)
    set(DOWNSPOUT_HAVE_VELOCILOOPS ON)
else()
    set(DOWNSPOUT_HAVE_VELOCILOOPS OFF)
endif()

add_subdirectory(src/common/sampleprofile)

if(DOWNSPOUT_BUILD_BASSGEN)
    add_subdirectory(plugins/bassgen)
endif()

if(DOWNSPOUT_BUILD_WORMS)
    add_subdirectory(plugins/worms)
endif()

if(DOWNSPOUT_BUILD_BUBBLES)
    add_subdirectory(plugins/bubbles)
endif()

if(DOWNSPOUT_BUILD_GATER)
    add_subdirectory(plugins/gater)
endif()

if(DOWNSPOUT_BUILD_PMIX)
    add_subdirectory(plugins/p-mix)
endif()

if(DOWNSPOUT_BUILD_EMIX)
    add_subdirectory(plugins/e-mix)
endif()

if(DOWNSPOUT_BUILD_BASSOPS)
    add_subdirectory(plugins/bassops)
endif()

if(DOWNSPOUT_BUILD_MMIX)
    add_subdirectory(plugins/m-mix)
endif()

if(DOWNSPOUT_BUILD_TMIX)
    add_subdirectory(plugins/t-mix)
endif()

if(DOWNSPOUT_BUILD_MIXGEN)
    add_subdirectory(plugins/mixgen)
endif()

if(DOWNSPOUT_BUILD_LOOPDELAY)
    add_subdirectory(plugins/loopdelay)
endif()

if(DOWNSPOUT_BUILD_LIGHTVERB)
    add_subdirectory(plugins/lightverb)
endif()

# Shared header-only code under include/downspout has its own suite here.
if(BUILD_TESTING)
    downspout_add_core_test(downspout_cellular_automaton_tests
        SOURCES tests/cellular_automaton_tests.cpp
        LIBS downspout-project-options)
endif()

if(BUILD_TESTING AND TARGET downspout_mixgen_core AND TARGET downspout_t_mix_core
   AND TARGET downspout_loopdelay_core AND TARGET downspout_lightverb_core)
    downspout_add_core_test(downspout_producer_bus_contract_tests
        SOURCES plugins/mixgen/tests/mixgen_t_mix_contract_tests.cpp
        LIBS downspout_mixgen_core downspout_t_mix_core
             downspout_loopdelay_core downspout_lightverb_core)
endif()

if(DOWNSPOUT_BUILD_MELGEN)
    add_subdirectory(plugins/melgen)
endif()

if(DOWNSPOUT_BUILD_RIFT)
    add_subdirectory(plugins/rift)
endif()

if(DOWNSPOUT_BUILD_ORCHID)
    add_subdirectory(plugins/orchid)
endif()

if(DOWNSPOUT_BUILD_AMBO)
    add_subdirectory(plugins/ambo)
endif()

if(DOWNSPOUT_BUILD_DRUMGEN)
    add_subdirectory(plugins/drumgen)
endif()

if(DOWNSPOUT_BUILD_DRUMKIT)
    add_subdirectory(plugins/drumkit)
endif()

if(DOWNSPOUT_BUILD_SYRINX)
    add_subdirectory(plugins/syrinx)
endif()

if(DOWNSPOUT_BUILD_CADENCE)
    add_subdirectory(plugins/cadence)
endif()

if(DOWNSPOUT_BUILD_ARPGEN)
    add_subdirectory(plugins/arpgen)
endif()

if(DOWNSPOUT_BUILD_COUNTERPOINTER)
    add_subdirectory(plugins/counterpointer)
endif()

if(DOWNSPOUT_BUILD_SIDECAR)
    add_subdirectory(plugins/sidecar)
endif()

if(DOWNSPOUT_BUILD_AI_COORDINATOR)
    if(TARGET downspout_sidecar_core)
        add_subdirectory(tools/ai-coordinator)
    else()
        message(WARNING "DOWNSPOUT_BUILD_AI_COORDINATOR requires downspout_sidecar_core; skipping coordinator")
    endif()
endif()

if(DOWNSPOUT_BUILD_GREMLIN)
    add_subdirectory(plugins/gremlin)
endif()

if(DOWNSPOUT_BUILD_GREMLIN_DRIVER)
    add_subdirectory(plugins/gremlin-driver)
endif()

if(DOWNSPOUT_BUILD_GROUND)
    add_subdirectory(plugins/ground)
endif()

if(DOWNSPOUT_BUILD_FLOOZY)
    add_subdirectory(plugins/floozy)
endif()

if(DOWNSPOUT_BUILD_BASILICO)
    add_subdirectory(plugins/basilico)
endif()

if(DOWNSPOUT_BUILD_CANTICLE)
    add_subdirectory(plugins/canticle)
endif()

if(DOWNSPOUT_BUILD_MOKA)
    add_subdirectory(plugins/moka)
endif()

if(DOWNSPOUT_BUILD_LUMA)
    add_subdirectory(plugins/luma)
endif()

if(DOWNSPOUT_BUILD_PAUNCHLAD)
    add_subdirectory(plugins/paunchlad)
endif()

if(DOWNSPOUT_BUILD_LIFEFORM)
    add_subdirectory(plugins/lifeform)
endif()

if(DOWNSPOUT_BUILD_XOXOLO)
    add_subdirectory(plugins/xoxolo)
endif()

if(DOWNSPOUT_BUILD_TUNEY_VST)
    add_subdirectory(plugins/tuney-vst)
endif()

if(DOWNSPOUT_BUILD_HARMONIC_ATLAS)
    add_subdirectory(plugins/harmonic-atlas)
endif()

if(DOWNSPOUT_BUILD_CONDUCTOR)
    add_subdirectory(plugins/conductor)
endif()

if(DOWNSPOUT_BUILD_DRIFT)
    add_subdirectory(plugins/drift)
endif()

if(DOWNSPOUT_BUILD_MNEMOSYNE)
    add_subdirectory(plugins/mnemosyne)
endif()

if(DOWNSPOUT_BUILD_POLYMETER)
    add_subdirectory(plugins/polymeter)
endif()

if(DOWNSPOUT_BUILD_ORACLE)
    add_subdirectory(plugins/oracle)
endif()

if(DOWNSPOUT_BUILD_MOSAIC)
    add_subdirectory(plugins/mosaic)
endif()

if(DOWNSPOUT_BUILD_RESONANCE_GARDEN)
    add_subdirectory(plugins/resonance-garden)
endif()

if(DOWNSPOUT_BUILD_ORBIT)
    add_subdirectory(plugins/orbit)
endif()

if(DOWNSPOUT_BUILD_GUARDIAN)
    add_subdirectory(plugins/guardian)
endif()

if(DOWNSPOUT_BUILD_MIDISCRIBE)
    add_subdirectory(plugins/midiscribe)
endif()

if(DOWNSPOUT_BUILD_POLYSCRIBE)
    add_subdirectory(plugins/polyscribe)
endif()

if(DOWNSPOUT_BUILD_SPLAY)
    add_subdirectory(plugins/splay)
endif()

if(DOWNSPOUT_BUILD_GATE)
    add_subdirectory(plugins/gate)
endif()

if(DOWNSPOUT_BUILD_TILT)
    add_subdirectory(plugins/tilt)
endif()

option(DOWNSPOUT_BUILD_FLUES_SYNTH_DRIVER "Configure the flues-synth-driver MIDI controller target" ON)
if(DOWNSPOUT_BUILD_FLUES_SYNTH_DRIVER)
    add_subdirectory(plugins/flues-synth-driver)
endif()

if(DOWNSPOUT_BUILD_CAMPIONE)
    add_subdirectory(plugins/campione)
endif()

if(DOWNSPOUT_BUILD_FONTANA)
    add_subdirectory(plugins/fontana)
endif()

if(DOWNSPOUT_BUILD_DAMIANO)
    add_subdirectory(plugins/damiano)
endif()

if(DOWNSPOUT_BUILD_CHIPPER)
    add_subdirectory(plugins/chipper)
endif()

if(DOWNSPOUT_BUILD_SKREAM)
    add_subdirectory(plugins/skream)
endif()

if(DOWNSPOUT_BUILD_MAGNETO)
    add_subdirectory(plugins/magneto)
endif()

if(DOWNSPOUT_BUILD_THUMPER)
    add_subdirectory(plugins/thumper)
endif()

if(DOWNSPOUT_BUILD_SNATCH)
    add_subdirectory(plugins/snatch)
endif()

if(DOWNSPOUT_BUILD_TOPS)
    add_subdirectory(plugins/tops)
endif()

if(DOWNSPOUT_BUILD_CLATTER)
    add_subdirectory(plugins/clatter)
endif()

if(DOWNSPOUT_BUILD_GASPIPE)
    add_subdirectory(plugins/gaspipe)
endif()

if(DOWNSPOUT_BUILD_NODAL)
    add_subdirectory(plugins/nodal)
endif()

if(DOWNSPOUT_BUILD_SPENSE)
    add_subdirectory(plugins/spense)
endif()

if(DOWNSPOUT_BUILD_HEAVYVERB)
    add_subdirectory(plugins/heavyverb)
endif()

if(DOWNSPOUT_BUILD_INTERLEAVER)
    add_subdirectory(plugins/interleaver)
endif()

if(DOWNSPOUT_BUILD_GHOST)
    add_subdirectory(plugins/ghost)
endif()

if(DOWNSPOUT_BUILD_SPLIFF)
    add_subdirectory(plugins/spliff)
endif()

if(DOWNSPOUT_BUILD_HELTERSKELTER)
    add_subdirectory(plugins/helterskelter)
endif()

if(DOWNSPOUT_BUILD_TREATMENT)
    add_subdirectory(plugins/treatment)
endif()

if(DOWNSPOUT_BUILD_VOXMOD)
    add_subdirectory(plugins/voxmod)
endif()

if(DOWNSPOUT_BUILD_SINEVOX)
    add_subdirectory(plugins/sinevox)
endif()

if(DOWNSPOUT_BUILD_PRIMEFOLD)
    add_subdirectory(plugins/primefold)
endif()

if(DOWNSPOUT_BUILD_QUEFRENCY)
    add_subdirectory(plugins/quefrency)
endif()

if(DOWNSPOUT_BUILD_KEYFRAME)
    add_subdirectory(plugins/keyframe)
endif()

if(DOWNSPOUT_BUILD_PLANK)
    add_subdirectory(plugins/plank)
endif()

if(DOWNSPOUT_BUILD_PRATT)
    add_subdirectory(plugins/pratt)
endif()

if(DOWNSPOUT_BUILD_RETUNE)
    add_subdirectory(plugins/retune)
endif()

if(DOWNSPOUT_BUILD_SPROUT)
    add_subdirectory(plugins/sprout)
endif()

if(DOWNSPOUT_BUILD_MARKOV)
    add_subdirectory(plugins/markov)
endif()

if(DOWNSPOUT_BUILD_MELEVOLVE)
    add_subdirectory(plugins/melevolve)
endif()

if(DOWNSPOUT_BUILD_BEARDS)
    add_subdirectory(plugins/beards)
endif()

if(DOWNSPOUT_BUILD_TRAJECTORY)
    add_subdirectory(plugins/trajectory)
endif()

if(DOWNSPOUT_BUILD_FATHOM)
    add_subdirectory(plugins/fathom)
endif()

if(DOWNSPOUT_BUILD_QUNE)
    add_subdirectory(plugins/qune)
endif()

if(DOWNSPOUT_BUILD_PRISM)
    add_subdirectory(plugins/prism)
endif()

if(DOWNSPOUT_BUILD_MOUTH)
    add_subdirectory(plugins/mouth)
endif()

if(DOWNSPOUT_BUILD_SIEVE)
    add_subdirectory(plugins/sieve)
endif()

if(DOWNSPOUT_BUILD_ZMORPH)
    add_subdirectory(plugins/zmorph)
endif()

if(DOWNSPOUT_BUILD_SCOPE)
    add_subdirectory(plugins/scope)
endif()

if(DOWNSPOUT_BUILD_GRIST)
    add_subdirectory(plugins/grist)
endif()

if(DOWNSPOUT_BUILD_SAM)
    add_subdirectory(plugins/sam)
endif()

if(DOWNSPOUT_BUILD_LADDER)
    add_subdirectory(plugins/ladder)
endif()

if(DOWNSPOUT_BUILD_GLUE)
    add_subdirectory(plugins/glue)
endif()

if(DOWNSPOUT_BUILD_OCTET)
    add_subdirectory(plugins/octet)
endif()

if(DOWNSPOUT_BUILD_TRIO)
    add_subdirectory(plugins/trio)
endif()

if(DOWNSPOUT_BUILD_INFRA)
    add_subdirectory(plugins/infra)
endif()

if(DOWNSPOUT_BUILD_SPINDOWN)
    add_subdirectory(plugins/spindown)
endif()

if(DOWNSPOUT_BUILD_WHEELHOUSE)
    add_subdirectory(plugins/wheelhouse)
endif()

if(DOWNSPOUT_BUILD_WHIRLIGIG)
    add_subdirectory(plugins/whirligig)
endif()

if(DOWNSPOUT_BUILD_CHORALE)
    add_subdirectory(plugins/chorale)
endif()

if(DOWNSPOUT_BUILD_SILKEN)
    add_subdirectory(plugins/silken)
endif()

if(DOWNSPOUT_BUILD_FRESCO)
    add_subdirectory(plugins/fresco)
endif()

if(DOWNSPOUT_BUILD_STRATA)
    add_subdirectory(plugins/strata)
endif()

if(DOWNSPOUT_BUILD_QUARTET)
    add_subdirectory(plugins/quartet)
endif()

if(DOWNSPOUT_BUILD_MONOCHORD)
    add_subdirectory(plugins/monochord)
endif()

if(DOWNSPOUT_BUILD_NAM)
    add_subdirectory(plugins/nam)
endif()

if(DOWNSPOUT_BUILD_PADDY)
    add_subdirectory(plugins/paddy)
endif()

if(DOWNSPOUT_BUILD_GENIE)
    add_subdirectory(plugins/genie)
endif()

if(DOWNSPOUT_BUILD_DAPPLE)
    add_subdirectory(plugins/dapple)
endif()

if(DOWNSPOUT_BUILD_BORE)
    add_subdirectory(plugins/bore)
endif()

if(DOWNSPOUT_BUILD_BOX)
    add_subdirectory(plugins/box)
endif()

if(DOWNSPOUT_BUILD_PADSEQ)
    add_subdirectory(plugins/padseq)
endif()

if(DOWNSPOUT_BUILD_ENERGISE)
    add_subdirectory(plugins/energise)
endif()

# The plugin profiles (plugins/*/profile.ttl) checked against the committed catalog (docs/catalog.json):
# vocabulary, required fields, symbols that exist, claims that match the ports. Needs Python with rdflib;
# without it the test is not registered (CI runs the same check in its own job). See docs/catalog.md.
if(BUILD_TESTING)
    find_package(Python3 COMPONENTS Interpreter QUIET)
    if(Python3_Interpreter_FOUND)
        execute_process(COMMAND "${Python3_EXECUTABLE}" -c "import rdflib"
                        RESULT_VARIABLE DOWNSPOUT_RDFLIB_MISSING OUTPUT_QUIET ERROR_QUIET)
    endif()
    if(Python3_Interpreter_FOUND AND NOT DOWNSPOUT_RDFLIB_MISSING)
        add_test(NAME catalog_profiles
                 COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/scripts/catalog/check_profiles.py"
                         "${CMAKE_CURRENT_SOURCE_DIR}")
    else()
        message(STATUS "catalog_profiles test skipped: needs Python 3 with rdflib")
    endif()
endif()
