cmake_minimum_required(VERSION 3.16)
project(rx LANGUAGES C)

list(APPEND CMAKE_MODULE_PATH "${CMAKE_CURRENT_SOURCE_DIR}/cmake")
include(RxVersion)
if(NOT RX_VERSION MATCHES "^[0-9]+\\.[0-9]+$")
    message(FATAL_ERROR "no version: '${RX_VERSION}'")
endif()
string(REGEX MATCH "^([0-9]+)\\." major "${RX_VERSION}")
set(RX_MAJOR ${CMAKE_MATCH_1})

get_cmake_property(multi GENERATOR_IS_MULTI_CONFIG)
if(multi)
    message(FATAL_ERROR "a multi-config generator")
endif()

# a long text (8192 lines and one more), the number on its last line taken out
set(text "a line of filler text\n")
foreach(i RANGE 12)
    set(text "${text}${text}")
endforeach()
set(text "${text}#define RX_MAGIC 42\n")
string(REGEX REPLACE ".*#define RX_MAGIC ([0-9]+).*" "\\1" magic "${text}")
string(REGEX MATCH "RX_([A-Z]+) [0-9]+" found "${text}")
string(LENGTH "${CMAKE_MATCH_1}" word_length)

string(REGEX MATCHALL "[0-9]+" numbers "a1b22c333")
list(LENGTH numbers number_count)
set(files a.c b.h c.c)
list(FILTER files INCLUDE REGEX "\\.c$")
list(LENGTH files c_count)

# a header written into the binary directory (edaxc's own, beside the sources)
file(MAKE_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}/generated)
file(WRITE ${CMAKE_CURRENT_BINARY_DIR}/generated/rx_generated.h "#define RX_GENERATED ")
file(APPEND ${CMAKE_CURRENT_BINARY_DIR}/generated/rx_generated.h "6\n")

add_library(rx STATIC src/rx.c)
target_include_directories(rx PUBLIC include PRIVATE ${CMAKE_CURRENT_BINARY_DIR}/generated)
target_compile_definitions(rx PRIVATE RX_MAGIC_VALUE=${magic} RX_MAJOR=${RX_MAJOR} RX_NUMBERS=${number_count}
                                      RX_C_FILES=${c_count} RX_WORD_LENGTH=${word_length})
