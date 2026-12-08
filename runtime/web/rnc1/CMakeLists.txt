cmake_minimum_required(VERSION 3.20)
project(amiga_web_rnc1 LANGUAGES CXX)

if(NOT EMSCRIPTEN)
    message(FATAL_ERROR "Configure the browser RNC1 decoder with Emscripten.")
endif()

set(ANCIENT_SOURCE_DIR "" CACHE PATH "Ancient v2.3.0 source directory")
if(NOT EXISTS "${ANCIENT_SOURCE_DIR}/api/ancient/ancient.hpp")
    message(FATAL_ERROR "Set ANCIENT_SOURCE_DIR to the Ancient v2.3.0 source checkout.")
endif()

file(STRINGS "${ANCIENT_SOURCE_DIR}/Makefile.am" ancient_sources
    REGEX "^LIBANCIENT_FILES_SRC [+]= src/.*[.]cpp$")
list(TRANSFORM ancient_sources REPLACE "^LIBANCIENT_FILES_SRC [+]= "
    "${ANCIENT_SOURCE_DIR}/")
add_executable(rnc1_codec codec.cpp ${ancient_sources})
target_compile_features(rnc1_codec PRIVATE cxx_std_17)
target_include_directories(rnc1_codec PRIVATE
    "${ANCIENT_SOURCE_DIR}/api"
    "${ANCIENT_SOURCE_DIR}/api/ancient")
target_compile_options(rnc1_codec PRIVATE -Oz -fexceptions)
target_link_options(rnc1_codec PRIVATE -Oz -fexceptions --no-entry
    "-sMODULARIZE=1"
    "-sEXPORT_ES6=1"
    "-sENVIRONMENT=web,worker"
    "-sALLOW_MEMORY_GROWTH=1"
    "-sMAXIMUM_MEMORY=67108864"
    "-sEXPORTED_RUNTIME_METHODS=HEAPU8"
    "-sEXPORTED_FUNCTIONS=_amiga_unpack_rnc1,_malloc,_free")
set_target_properties(rnc1_codec PROPERTIES OUTPUT_NAME "rnc1-codec" SUFFIX ".mjs")

configure_file(unpack.mjs unpack.mjs COPYONLY)
configure_file("${ANCIENT_SOURCE_DIR}/LICENSE" Ancient-LICENSE.txt COPYONLY)
configure_file("${ANCIENT_SOURCE_DIR}/LICENSE.bzip2" Ancient-BZip2-LICENSE.txt COPYONLY)
