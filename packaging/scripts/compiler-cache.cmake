# Folio uses headers, so C++20 module scanning adds no dependency information.
# Recent GCC versions otherwise pass module-map flags that ccache cannot cache.
set(CMAKE_CXX_SCAN_FOR_MODULES OFF)
find_program(FOLIO_CCACHE ccache REQUIRED)
set(CMAKE_CXX_COMPILER_LAUNCHER "${FOLIO_CCACHE}")

# Keep ccache's directory hashing enabled. Give __FILE__ and DWARF consistent
# paths when a native package is built in a new disposable directory.
file(RELATIVE_PATH folio_relative_source "${CMAKE_BINARY_DIR}" "${CMAKE_SOURCE_DIR}")
add_compile_options(
    "-ffile-prefix-map=${folio_relative_source}=/folio/source"
    "-ffile-prefix-map=${CMAKE_SOURCE_DIR}=/folio/source"
    "-ffile-prefix-map=${CMAKE_BINARY_DIR}=/folio/build"
    "-fdebug-prefix-map=${CMAKE_SOURCE_DIR}=/folio/source"
    "-fdebug-prefix-map=${CMAKE_BINARY_DIR}=/folio/build")

# Fedora's hardening flags use preprocessor mode. The extra GCC working
# directory marker in that mode still contains the original disposable path.
if("$ENV{FOLIO_COMPILER_CACHE_FORMAT}" STREQUAL "fedora-rpm")
    add_compile_options("$<$<CXX_COMPILER_ID:GNU>:-fno-working-directory>")
endif()
