// csoarc - command line tool and test driver for the csoarchive library
//
//   csoarc list <file.nar|file.pak>                    entries: type, size, stored size, path
//   csoarc extract <file.nar|file.pak> <entry> <out>   one entry, exact stored path
//   csoarc hash <file.nar|file.pak>...                 FNV-1a 64 of every entry ("<hash> <size> <path>"), for comparisons
//   csoarc mount <install root> [locale]               mount like the game, print prefixes / archives / messages
//   csoarc find <install root> <locale|-> <name>...    game lookup: where each relative name comes from
//   csoarc get <install root> <locale|-> <name> <out>  game lookup + read
#include <chrono>
#include <cinttypes>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <string>
#include <vector>

#include "csoarchive/game_archives.h"
#include "csoarchive/nar.h"
#include "csoarchive/pak.h"

using namespace csoarc;

namespace {

bool EndsWith(const std::string& s, const char* ext) {
    const size_t n = std::strlen(ext);
    if (s.size() < n) return false;
    for (size_t i = 0; i < n; ++i) {
        char c = s[s.size() - n + i];
        if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
        if (c != ext[i]) return false;
    }
    return true;
}

uint64_t Fnv1a64(const std::vector<uint8_t>& d) {
    uint64_t h = 1469598103934665603ull;
    for (uint8_t b : d) {
        h ^= b;
        h *= 1099511628211ull;
    }
    return h;
}

bool WriteFile(const std::string& path, const std::vector<uint8_t>& d) {
    std::ofstream f(path, std::ios::binary);
    f.write(reinterpret_cast<const char*>(d.data()), static_cast<std::streamsize>(d.size()));
    return static_cast<bool>(f);
}

// Visits the entries of one archive: fn(path, size, stored size, type, read)
template <typename Fn>
int WithArchive(const std::string& path, Fn fn) {
    if (EndsWith(path, ".nar")) {
        nar::Archive a;
        if (!a.Open(path)) {
            std::fprintf(stderr, "%s: %s\n", path.c_str(), a.Error().c_str());
            return 1;
        }
        for (const auto& e : a.Entries())
            fn(e.path, uint64_t(e.size), uint64_t(e.storedSize), uint32_t(e.type),
               [&](std::vector<uint8_t>& out) { return a.Read(e, out); });
        return 0;
    }
    pak::Package p;
    if (!p.Open(path)) {
        std::fprintf(stderr, "%s: %s\n", path.c_str(), p.ErrorText().c_str());
        return 1;
    }
    for (const auto& e : p.Entries())
        fn(e.name, uint64_t(e.realSize), uint64_t(e.packedSize), e.type,
           [&](std::vector<uint8_t>& out) { return p.Read(e, out); });
    return 0;
}

const char* SourceName(FoundFile::Source s) {
    switch (s) {
        case FoundFile::Source::Package: return "pak";
        case FoundFile::Source::Nar: return "nar";
        case FoundFile::Source::Disk: return "disk";
        default: return "-";
    }
}

std::string ArchiveName(const GameArchives& g, const FoundFile& f) {
    if (f.source == FoundFile::Source::Package) return g.Packages()[f.archive]->Path();
    if (f.source == FoundFile::Source::Nar) return g.Nars()[f.archive]->Path();
    return std::string();
}

int Usage() {
    std::fprintf(stderr,
                 "usage: csoarc list|hash <archive>... | extract <archive> <entry> <out> | mount <root> [locale] |\n"
                 "              find <root> <locale|-> <name>... | get <root> <locale|-> <name> <out>\n");
    return 2;
}

}  // namespace

int main(int argc, char** argv) {
    if (argc < 3) return Usage();
    const std::string cmd = argv[1];
    if (cmd == "list") {
        return WithArchive(argv[2], [](const std::string& p, uint64_t size, uint64_t stored, uint32_t type, auto&&) {
            std::printf("%2u %10" PRIu64 " %10" PRIu64 " %s\n", type, size, stored, p.c_str());
        });
    }
    if (cmd == "extract" && argc == 5) {
        const std::string want = argv[3];
        bool found = false, ok = false;
        int rc = WithArchive(argv[2], [&](const std::string& p, uint64_t, uint64_t, uint32_t, auto&& read) {
            if (found || p != want) return;
            found = true;
            std::vector<uint8_t> d;
            ok = read(d) && WriteFile(argv[4], d);
        });
        if (rc) return rc;
        if (!found) std::fprintf(stderr, "no entry %s\n", want.c_str());
        return found && ok ? 0 : 1;
    }
    if (cmd == "hash") {
        int rc = 0;
        for (int i = 2; i < argc; ++i) {
            uint64_t n = 0, failed = 0;
            rc |= WithArchive(argv[i], [&](const std::string& p, uint64_t, uint64_t, uint32_t, auto&& read) {
                std::vector<uint8_t> d;
                ++n;
                if (!read(d)) {
                    ++failed;
                    std::printf("FAILED %s\n", p.c_str());
                    return;
                }
                std::printf("%016" PRIx64 " %zu %s\n", Fnv1a64(d), d.size(), p.c_str());
            });
            std::fprintf(stderr, "%s: %" PRIu64 " entries, %" PRIu64 " failed\n", argv[i], n, failed);
            if (failed) rc = 1;
        }
        return rc;
    }
    if (cmd == "mount" || cmd == "find" || cmd == "get") {
        const std::string locale = argc > 3 && std::string(argv[3]) != "-" ? argv[3] : "";
        GameArchives g;
        const auto t0 = std::chrono::steady_clock::now();
        const bool ok = g.Mount(argv[2], locale);
        const auto ms =
            std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - t0).count();
        for (const auto& m : g.Messages()) std::fprintf(stderr, "%s\n", m.c_str());
        if (!ok) {
            std::fprintf(stderr, "nothing mounted under %s\n", argv[2]);
            return 1;
        }
        if (cmd == "mount") {
            std::printf("install root: %s (%s)\nmounted in %lld ms\nsearch prefixes:", argv[2],
                        GameArchives::IsInstallRoot(argv[2]) ? "CSO install" : "not an install root",
                        static_cast<long long>(ms));
            for (const auto& p : g.SearchPrefixes()) std::printf(" %s", p.c_str());
            size_t pe = 0, ne = 0, visible = 0;
            for (const auto& p : g.Packages()) pe += p->Entries().size();
            for (const auto& a : g.Nars()) ne += a->Entries().size();
            g.ForEachEntry([&](const FoundFile&) { ++visible; });
            std::printf("\npackages: %zu (%zu entries)\nnars: %zu (%zu entries)\nvisible entries: %zu\n", g.Packages().size(),
                        pe, g.Nars().size(), ne, visible);
            for (const auto& a : g.Nars()) std::printf("  %s: %zu\n", a->Path().c_str(), a->Entries().size());
            const auto l0 = std::chrono::steady_clock::now();
            const auto locales = GameArchives::ListLocales(argv[2]);
            const auto lms =
                std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - l0).count();
            std::printf("locales (%lld ms):", static_cast<long long>(lms));
            for (const auto& l : locales) std::printf(" %s", l.c_str());
            std::printf("\n");
            return 0;
        }
        if (cmd == "find") {
            int rc = 0;
            for (int i = 4; i < argc; ++i) {
                FoundFile f;
                if (!g.Find(argv[i], f)) {
                    std::printf("%s: not found\n", argv[i]);
                    rc = 1;
                    continue;
                }
                std::printf("%s: %s %s %" PRIu64 " bytes (%s)\n", argv[i], SourceName(f.source), f.archivePath.c_str(), f.size,
                            ArchiveName(g, f).c_str());
            }
            return rc;
        }
        if (argc != 6) return Usage();
        std::vector<uint8_t> d;
        if (!g.ReadFile(argv[4], d)) {
            std::fprintf(stderr, "%s: not found or unreadable\n", argv[4]);
            return 1;
        }
        return WriteFile(argv[5], d) ? 0 : 1;
    }
    return Usage();
}
