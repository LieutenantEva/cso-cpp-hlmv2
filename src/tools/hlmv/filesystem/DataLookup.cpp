#include <system_error>

#include "utility/PlatUtils.h"

#include "CGameArchives.h"

#include "DataLookup.h"

namespace fs = std::filesystem;

namespace filesystem
{
namespace
{
/**
*	The game's roots without an install mounted (csoarc::GameArchives::Mount order, no locale).
*/
const char* const DEFAULT_ARCHIVE_ROOTS[] =
{
	"fixtrike",
	"lstrike/common",
	"fstrike",
	"estrike",
	"dstrike",
	"cstrike",
	"valve",
	"resource",
};

bool IsFile( const fs::path& path )
{
	std::error_code error;
	return fs::is_regular_file( path, error );
}

/**
*	A game path made relative ("/models/a.mdl" -> "models/a.mdl"); empty for an absolute or empty path.
*/
fs::path GamePath( const std::string& relativePath )
{
	size_t start = 0;

	while( start < relativePath.size() && ( relativePath[ start ] == '/' || relativePath[ start ] == '\\' ) )
		++start;

	if( start >= relativePath.size() )
		return {};

	auto path = fs::u8path( relativePath.substr( start ) );

	if( path.has_root_name() || path.has_root_directory() )
		return {};

	return path;
}
}

const fs::path& GetDataDir()
{
	static const fs::path dataDir = []()
	{
		bool bSuccess = false;
		const auto exeFileName = plat::GetExeFileName( &bSuccess );

		std::error_code error;

		//The viewer makes its folder the current directory at startup, so that is the fallback.
		const fs::path exeDir = bSuccess && !exeFileName.empty() ? fs::path( exeFileName ).parent_path() : fs::current_path( error );

		return ( exeDir / "data" ).lexically_normal();
	}();

	return dataDir;
}

fs::path GetCsomvDataDir()
{
	return GetDataDir() / "csomv";
}

std::vector<std::string> GetArchiveRoots()
{
	std::vector<std::string> roots;

	if( const auto& archives = CGameArchives::Instance(); archives.IsMounted() )
	{
		for( std::string prefix : archives.GetArchives().SearchPrefixes() )
		{
			while( !prefix.empty() && prefix.front() == '/' )
				prefix.erase( prefix.begin() );

			while( !prefix.empty() && prefix.back() == '/' )
				prefix.pop_back();

			if( !prefix.empty() )
				roots.push_back( std::move( prefix ) );
		}
	}

	if( roots.empty() )
		roots.assign( std::begin( DEFAULT_ARCHIVE_ROOTS ), std::end( DEFAULT_ARCHIVE_ROOTS ) );

	return roots;
}

bool IsOpenedFromArchives( const std::string& modelFilePath )
{
	const auto& archives = CGameArchives::Instance();
	return !modelFilePath.empty() && archives.IsMounted() && archives.IsCachePath( modelFilePath );
}

fs::path FindFileNextToModel( const std::string& modelFilePath, const std::string& relativePath )
{
	if( modelFilePath.empty() || IsOpenedFromArchives( modelFilePath ) )
		return {};

	const auto gamePath = GamePath( relativePath );

	if( gamePath.empty() || !gamePath.has_filename() )
		return {};

	const auto candidate = fs::u8path( modelFilePath ).parent_path() / gamePath.filename();

	if( !IsFile( candidate ) )
		return {};

	//Loose files inside the install's Data folder do not override the archives (the game reads them last).
	if( CGameArchives::Instance().IsInDataDir( candidate.u8string() ) )
		return {};

	return candidate;
}

fs::path FindDataFile( const std::string& relativePath )
{
	const auto gamePath = GamePath( relativePath );

	if( gamePath.empty() )
		return {};

	const auto& dataDir = GetDataDir();

	if( auto candidate = dataDir / gamePath; IsFile( candidate ) )
		return candidate;

	for( const auto& root : GetArchiveRoots() )
	{
		if( auto candidate = dataDir / fs::u8path( root ) / gamePath; IsFile( candidate ) )
			return candidate;
	}

	return {};
}

fs::path ResolveFile( const std::string& modelFilePath, const std::string& relativePath )
{
	if( relativePath.empty() )
		return {};

	const bool bArchivesOnly = IsOpenedFromArchives( modelFilePath );

	if( !bArchivesOnly )
	{
		if( auto file = FindFileNextToModel( modelFilePath, relativePath ); !file.empty() )
			return file;

		if( auto file = FindDataFile( relativePath ); !file.empty() )
			return file;
	}

	if( auto& archives = CGameArchives::Instance(); archives.IsMounted() )
	{
		if( const auto file = archives.ResolveGameFile( relativePath ); !file.empty() )
			return fs::u8path( file );
	}

	return {};
}
}
