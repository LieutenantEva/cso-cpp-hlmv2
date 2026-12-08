#csoarchive: .nar / .pak readers. Its csoarc tool is built when the library is built on its own (cmake -S src/libs/csoarchive).
set(CSOARCHIVE_BUILD_TOOLS OFF CACHE BOOL "" FORCE)
add_subdirectory(libs/csoarchive)

add_subdirectory(tools)
