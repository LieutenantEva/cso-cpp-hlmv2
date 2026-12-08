cmake_minimum_required(VERSION 3.16)

# csoarchive - portable readers for Counter-Strike Online .nar / .pak archives and the game's file lookup.
# Builds on its own (cmake -S src/libs/csoarchive -B build) or as part of the viewer.
if(CMAKE_CURRENT_SOURCE_DIR STREQUAL CMAKE_SOURCE_DIR)
	project(csoarchive C CXX)
	set(CMAKE_CXX_STANDARD 17)
	set(CMAKE_CXX_STANDARD_REQUIRED ON)
endif()

option(CSOARCHIVE_BUILD_TOOLS "Build the csoarc command line tool" ON)

# bzip2 1.0.2 (NAR tables of contents), unmodified
add_library(csoarc_bzip2 STATIC
	externals/bzip2/blocksort.c
	externals/bzip2/bzlib.c
	externals/bzip2/compress.c
	externals/bzip2/crctable.c
	externals/bzip2/decompress.c
	externals/bzip2/huffman.c
	externals/bzip2/randtable.c)
target_include_directories(csoarc_bzip2 PUBLIC externals/bzip2)
target_compile_definitions(csoarc_bzip2 PRIVATE $<$<C_COMPILER_ID:MSVC>:_CRT_SECURE_NO_WARNINGS>)

# zlib 1.2.11, inflate only, unmodified; Z_PREFIX keeps its symbols apart from other zlib copies (wxWidgets has one)
add_library(csoarc_zlib STATIC
	externals/zlib/adler32.c
	externals/zlib/crc32.c
	externals/zlib/inffast.c
	externals/zlib/inflate.c
	externals/zlib/inftrees.c
	externals/zlib/zutil.c)
target_include_directories(csoarc_zlib PUBLIC externals/zlib)
target_compile_definitions(csoarc_zlib PUBLIC Z_PREFIX PRIVATE $<$<C_COMPILER_ID:MSVC>:_CRT_SECURE_NO_WARNINGS>)

if(NOT MSVC)
	# old upstream C code: keep its warnings out of the way
	target_compile_options(csoarc_bzip2 PRIVATE -w)
	target_compile_options(csoarc_zlib PRIVATE -w)
endif()

add_library(csoarchive STATIC
	include/csoarchive/game_archives.h
	include/csoarchive/nar.h
	include/csoarchive/pak.h
	src/binary_file.cpp
	src/binary_file.h
	src/game_archives.cpp
	src/nar.cpp
	src/pak.cpp
	src/snow2.cpp
	src/snow2.h)
target_include_directories(csoarchive PUBLIC include PRIVATE src)
target_link_libraries(csoarchive PRIVATE csoarc_bzip2 csoarc_zlib)
target_compile_features(csoarchive PUBLIC cxx_std_17)
find_package(Threads)
if(Threads_FOUND)
	target_link_libraries(csoarchive PUBLIC Threads::Threads)
endif()
if(CMAKE_CXX_COMPILER_ID STREQUAL "GNU" AND CMAKE_CXX_COMPILER_VERSION VERSION_LESS 9)
	target_link_libraries(csoarchive PUBLIC stdc++fs)
endif()

if(CSOARCHIVE_BUILD_TOOLS)
	add_executable(csoarc tools/csoarc.cpp)
	target_link_libraries(csoarc PRIVATE csoarchive)
endif()
