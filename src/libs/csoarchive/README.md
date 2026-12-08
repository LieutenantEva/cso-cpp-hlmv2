# csoarchive

Portable C++17 readers for Counter-Strike Online game archives, and the game's file lookup over an install.

* `csoarchive/nar.h`: `.nar` archives (`Data/*.nar`): bzip2 table of contents behind an XOR key; entries stored raw,
  XORed, or XORed and LZSS packed.
* `csoarchive/pak.h`: `.pak` packages (`Data/Packer/*.pak`): SNOW 2.0 encrypted header, index and data, data optionally
  zlib compressed.
* `csoarchive/game_archives.h`: mounts an install root and finds files the way the game does (FileSystem_Nar.dll as
  hw.dll sets it up): search folders `fixtrike`, [`lstrike/locale_<loc>`, `cstrike_<loc>.nar`], `lstrike/common`,
  `fstrike`, `estrike`, `dstrike`, `cstrike`, `valve`, `resource`; packages before NARs in each; the first package by
  file name wins a duplicate; then the loose file under `Data`. Only the indexes are read when mounting; contents are
  read on demand.

No platform headers are used (files are read through `std::filesystem` / `std::ifstream`, paths are UTF-8), and the
readers do not depend on the size of `long`, so the same code builds for Windows (MSVC, MinGW) and Linux.

## Building

The viewer builds the library from `src/CMakeLists.txt`. On its own it also builds the `csoarc` tool:

```
cmake -S src/libs/csoarchive -B build-csoarc -DCMAKE_BUILD_TYPE=Release
cmake --build build-csoarc
```

```
csoarc list    <archive.nar|archive.pak> ...
csoarc hash    <archive> ...                      FNV-1a 64 of every entry: "<hash> <size> <path>"
csoarc extract <archive> <entry path> <output file>
csoarc mount   <install root> [locale]            mounted archives, search folders and the install's locales
csoarc find    <install root> <locale|-> <name> ... which archive the game takes a file from
csoarc get     <install root> <locale|-> <name> <output file>
```

## Verification

`csoarc hash` over a full KR install (6 NARs, 130 packages, 72,821 entries, 17.8 GB) gives the same hashes as a dumper
built from the FileSystem_Nar.dll mirror sources, from x64 GCC and x86 MSVC (`/W4` clean) builds. A Linux build
(Debian, GCC 14, CMake 3.31, `-Wall -Wextra` clean) gives the same hashes on a 15 archive subset (11,855 entries) and
the same lookups.

An x86 NA install (608 packages) mounts completely and every entry of its 623 archives decodes. Archive files are only
held open during a read, because the MSVC C runtime allows 512 open streams.

## Provenance and licences

* NAR and PAK reading, key derivation and the lookup rules are ported from the FileSystem_Nar.dll reconstruction
  (cso-cpp-filesystemnar, same author, GPLv3), as is the rest of this repository.
* SNOW 2.0 (`src/snow2.cpp`) is an own implementation from the published cipher specification (Ekdahl and Johansson,
  2002); its tables are computed at start-up. It was checked against the reference implementation word for word.
* `externals/bzip2`: bzip2 1.0.2 decompression sources, BSD-style licence (`externals/bzip2/LICENSE`).
* `externals/zlib`: zlib 1.2.11 inflate sources, zlib licence (in `externals/zlib/zlib.h` and `README`), built with
  `Z_PREFIX` so it does not clash with another zlib in the same program.
