# genie_breed command-line test (run by CTest with -DTOOL, -DMODELS, -DWORK).
#
# Asserts what a caller sees: the models are listed, a starter writes a preset and a WAV,
# a breed writes four distinct variants that sound different from the parent, the same
# seed gives the same files, another seed other variants, render reproduces a variant's
# WAV, and bad input fails.

cmake_minimum_required(VERSION 3.19)

function(run out_var)
    execute_process(COMMAND ${TOOL} ${ARGN} --models ${MODELS}
        RESULT_VARIABLE rc OUTPUT_VARIABLE stdout ERROR_VARIABLE stderr)
    if(NOT rc EQUAL 0)
        message(FATAL_ERROR "genie_breed ${ARGN} failed (${rc}): ${stderr}")
    endif()
    set(${out_var} "${stdout}" PARENT_SCOPE)
endfunction()

function(expect_failure)
    execute_process(COMMAND ${TOOL} ${ARGN} --models ${MODELS}
        RESULT_VARIABLE rc OUTPUT_QUIET ERROR_QUIET)
    if(rc EQUAL 0)
        message(FATAL_ERROR "genie_breed ${ARGN} should have failed")
    endif()
endfunction()

# check("message" condition...): the condition is passed unquoted so if() sees its operators.
function(check msg)
    if(NOT (${ARGN}))
        message(FATAL_ERROR "${msg}")
    endif()
endfunction()

file(REMOVE_RECURSE ${WORK})
file(MAKE_DIRECTORY ${WORK})

# models
run(listing models)
string(JSON n LENGTH "${listing}")
check("expected 11 models, got ${n}" n EQUAL 11)

# starter
run(st starter flute --out ${WORK}/start)
string(JSON base GET "${st}" base)
check("starter base is ${base}" base STREQUAL flute)
foreach(f flute.genie flute.wav)
    check("starter did not write ${f}" EXISTS ${WORK}/start/${f})
endforeach()
file(SIZE ${WORK}/start/flute.wav wav_size)
check("flute.wav is only ${wav_size} bytes" wav_size GREATER 400000)   # 2.4 s, 48 kHz stereo float
string(JSON level GET "${st}" descriptor level_db)
check("the starter is silent (${level} dB)" level GREATER -60)
file(SHA256 ${WORK}/start/flute.wav parent_wav)
string(JSON parent_id GET "${st}" id)

# breed: four variants, distinct from the parent and from each other
function(breed_into dir seed out_var)
    run(report breed ${WORK}/start/flute.genie --out ${dir} --seed ${seed} --distance 0.5 --candidates 12)
    set(${out_var} "${report}" PARENT_SCOPE)
endfunction()

breed_into(${WORK}/a 3 ra)
string(JSON count LENGTH "${ra}" variants)
check("expected 4 variants, got ${count}" count EQUAL 4)
set(ids "")
math(EXPR last "${count} - 1")
foreach(i RANGE ${last})
    string(JSON id GET "${ra}" variants ${i} id)
    string(JSON preset GET "${ra}" variants ${i} preset)
    string(JSON wav GET "${ra}" variants ${i} wav)
    string(JSON dist GET "${ra}" variants ${i} distance_from_parent)
    string(JSON nchanges LENGTH "${ra}" variants ${i} changes)
    check("variant ${i} preset missing" EXISTS ${preset})
    check("variant ${i} is the parent" NOT id STREQUAL parent_id)
    check("variant ${i} is only ${dist} from the parent" NOT dist LESS 0.3)
    check("variant ${i} lists no changes" nchanges GREATER 0)
    file(SHA256 ${wav} h)
    check("variant ${i} renders the parent's audio" NOT h STREQUAL parent_wav)
    list(FIND ids ${id} dup)
    check("variant ${i} repeats another" dup EQUAL -1)
    list(APPEND ids ${id})
endforeach()

# the same seed gives the same files
breed_into(${WORK}/b 3 rb)
file(GLOB a_files RELATIVE ${WORK}/a ${WORK}/a/*)
file(GLOB b_files RELATIVE ${WORK}/b ${WORK}/b/*)
check("same seed, different file names" a_files STREQUAL b_files)
foreach(f ${a_files})
    file(SHA256 ${WORK}/a/${f} ha)
    file(SHA256 ${WORK}/b/${f} hb)
    check("same seed, ${f} differs" ha STREQUAL hb)
endforeach()

# another seed gives other variants
breed_into(${WORK}/c 4 rc)
string(JSON first_c GET "${rc}" variants 0 id)
list(FIND ids ${first_c} same)
check("seed 4 repeated a seed 3 variant" same EQUAL -1)

# render reproduces a variant's WAV
string(JSON v1 GET "${ra}" variants 0 preset)
string(JSON v1wav GET "${ra}" variants 0 wav)
run(rr render ${v1} --out ${WORK}/render/v1.wav)
file(SHA256 ${WORK}/render/v1.wav hr)
file(SHA256 ${v1wav} hv)
check("render did not reproduce the variant's WAV" hr STREQUAL hv)

# bad input
expect_failure(starter kazoo --out ${WORK}/bad)
expect_failure(breed ${WORK}/start/flute.genie --out ${WORK}/bad --distance 2)
expect_failure(breed ${WORK}/missing.genie --out ${WORK}/bad)
expect_failure(render ${WORK}/start/flute.genie)

message(STATUS "genie_breed: models, starter, breed (4 variants, deterministic), render and errors OK")
