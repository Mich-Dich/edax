# RX_VERSION from the header: the line found with file(STRINGS REGEX), the number taken out of it
file(STRINGS "${CMAKE_CURRENT_SOURCE_DIR}/include/rx/rx.h" version_line REGEX "^#define RX_VERSION_TEXT ")
string(REGEX REPLACE "^#define RX_VERSION_TEXT \"([0-9.]+)\"$" "\\1" RX_VERSION "${version_line}")
