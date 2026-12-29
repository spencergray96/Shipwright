# Copies rs-music.o2r from the RS install root into MODS when it differs (sturdy-bassoon#358). Run with cmake -P by the
# RsMusicArchive target. The root is RS_PROPS_ROOT, as for every RS step, else DEFAULT_ROOT.
set(root "$ENV{RS_PROPS_ROOT}")
if(root STREQUAL "")
    set(root "${DEFAULT_ROOT}")
endif()
file(TO_CMAKE_PATH "${root}/music/rs-music.o2r" archive)
if(EXISTS "${archive}")
    file(MAKE_DIRECTORY "${MODS}")
    execute_process(COMMAND ${CMAKE_COMMAND} -E copy_if_different "${archive}" "${MODS}/rs-music.o2r" RESULT_VARIABLE rc)
    if(NOT rc EQUAL 0)
        execute_process(COMMAND ${CMAKE_COMMAND} -E echo
            "RsMusicArchive : warning RSMUSIC : could not write ${MODS}/rs-music.o2r (is the game running?)")
    endif()
elseif(NOT EXISTS "${MODS}/rs-music.o2r")
    execute_process(COMMAND ${CMAKE_COMMAND} -E echo
        "RsMusicArchive : warning RSMUSIC : no ${archive}, so zones with RS music are silent; run npm run import:rs-music in sturdy-bassoon/tools/grid-scene-tool, then build again")
endif()
