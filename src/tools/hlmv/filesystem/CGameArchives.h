#ifndef FILESYSTEM_CGAMEARCHIVES_H
#define FILESYSTEM_CGAMEARCHIVES_H

#include <string>
#include <vector>

#include "csoarchive/game_archives.h"

namespace filesystem
{
/**
*	The .nar / .pak archives of a CSO install (game configuration base path = install root with Data and Data/Packer).
*
*	Only the archive indexes are read when mounting. Files are extracted on demand into a cache folder (one per install
*	and locale, under the system temp folder) and the loaders get the path of the extracted copy, so every loader keeps
*	reading plain files. The cache mirrors the archive paths: <cache>/<archive path>, e.g. <cache>/estrike/models/a.mdl.
*
*	Lookup order of a relative game name: the game's (csoarc::GameArchives, packages before NARs per search prefix).
*	A model opened from the archives (a cache path) takes its related files from the archives only; a model opened from
*	disk takes them from its folder and the viewer's data folder first (see filesystem::ResolveFile).
*/
class CGameArchives final
{
public:
	static CGameArchives& Instance();

	static bool IsInstallRoot( const std::string& szDir );

	/**
	*	The locales of an install root (UTF-8), sorted: the lstrike/locale_<loc> folders of its packages and its
	*	cstrike_<loc>.nar files. Reads every package index.
	*/
	static std::vector<std::string> ListLocales( const std::string& szDir );

	/**
	*	Mounts the archives of an install root (UTF-8). Does nothing if the same root and locale are already mounted.
	*	@return Whether anything was mounted.
	*/
	bool Mount( const std::string& szInstallRoot, const std::string& szLocale );
	void Unmount();
	bool IsMounted() const { return m_Archives.IsMounted(); }

	const csoarc::GameArchives& GetArchives() const { return m_Archives; }

	const std::string& GetCacheDir() const { return m_szCacheDir; }

	/**
	*	@return The archive path of a file in the cache ("estrike/models/a.mdl"), or an empty string if the path is not in it.
	*/
	std::string GetArchivePathOfCacheFile( const std::string& szPath ) const;
	bool IsCachePath( const std::string& szPath ) const { return !GetArchivePathOfCacheFile( szPath ).empty(); }

	/**
	*	@return Whether the path is inside the mounted install's Data folder (loose files there do not override archives).
	*/
	bool IsInDataDir( const std::string& szPath ) const;

	/**
	*	Game lookup of a relative name ("models/v_ak47.mdl"), extracted to the cache.
	*	@param bIncludeDisk Also the loose file under Data (last, like the game).
	*	@return Path of the file to read (cache copy, or the loose file), empty if not found.
	*/
	std::string ResolveGameFile( const std::string& szRelativeName, bool bIncludeDisk = true );

	/**
	*	Extracts an exact archive path ("lstrike/common/models/a.mdl") to the cache.
	*	@return The cache path, empty on failure.
	*/
	std::string ExtractArchivePath( const std::string& szArchivePath );

	/**
	*	Prepares a model stored in the archives for loading: extracts it and the files the game loads by its name
	*	(<name>T.mdl, <name>NN.mdl sequence groups, <name>N.seq) next to it in the cache, each found with the game lookup.
	*	@return The cache path of the model, empty on failure.
	*/
	std::string PrepareModel( const std::string& szArchivePath );

	/**
	*	Relative game name of an archive path ("lstrike/common/models/a.mdl" -> "models/a.mdl"), empty if none.
	*/
	std::string GetRelativeName( const std::string& szArchivePath ) const { return m_Archives.RelativeName( szArchivePath ); }

private:
	CGameArchives() = default;

	std::string Extract( const csoarc::FoundFile& file, const std::string& szCachePath, bool bForce );
	std::string CachePathOf( const std::string& szArchivePath ) const;

	csoarc::GameArchives m_Archives;
	std::string m_szRoot;
	std::string m_szLocale;
	std::string m_szCacheDir;
};
}

#endif //FILESYSTEM_CGAMEARCHIVES_H
