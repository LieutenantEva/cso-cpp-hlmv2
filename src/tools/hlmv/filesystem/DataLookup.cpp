#include <cctype>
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

namespace
{
/**
*	The extension of a path in lower case, with the dot (".cso"), empty if none.
*/
std::string LowerExtension( const std::string& path )
{
	const auto dot = path.find_last_of( '.' );

	if( dot == std::string::npos || path.find_first_of( "/\\", dot ) != std::string::npos )
		return {};

	std::string extension = path.substr( dot );

	for( auto& c : extension )
		c = static_cast<char>( std::tolower( static_cast<unsigned char>( c ) ) );

	return extension;
}

/**
*	The names to try at one lookup step: the name, then its plain twin for an encrypted name.
*/
std::vector<std::string> NamesToTry( const std::string& relativePath )
{
	std::vector<std::string> names{ relativePath };

	if( auto plain = GetPlainFileName( relativePath ); !plain.empty() )
		names.push_back( std::move( plain ) );

	return names;
}

fs::path FindNextToModelExact( const std::string& modelFilePath, const std::string& relativePath )
{
	const auto gamePath = GamePath( relativePath );

	if( gamePath.empty() || !gamePath.has_filename() )
		return {};

	const auto candidate = fs::u8path( modelFilePath ).parent_path() / gamePath.filename();

	if( !IsFile( candidate ) )
		return {};

	//Loose files inside the install's Data folder do not override the archives (the game reads them last).
	if( CGameArchives::Instance().IsInDataDir( candidate.u8string() ) )
		return {};

	return candidate.lexically_normal();
}

fs::path FindInDir( const fs::path& dir, const std::vector<std::string>& names )
{
	for( const auto& name : names )
	{
		if( const auto gamePath = GamePath( name ); !gamePath.empty() )
		{
			if( auto candidate = dir / gamePath; IsFile( candidate ) )
				return candidate.lexically_normal();
		}
	}

	return {};
}
}

std::string GetPlainFileName( const std::string& relativePath )
{
	const std::string extension = LowerExtension( relativePath );

	const char* pszPlain = extension == ".cso" ? ".csv" : extension == ".jsoo" ? ".json" : nullptr;

	if( !pszPlain )
		return {};

	return relativePath.substr( 0, relativePath.size() - extension.size() ) + pszPlain;
}

bool IsEncryptedFileName( const std::string& path )
{
	const std::string extension = LowerExtension( path );
	return extension == ".cso" || extension == ".jsoo";
}

fs::path FindFileNextToModel( const std::string& modelFilePath, const std::string& relativePath )
{
	if( modelFilePath.empty() || IsOpenedFromArchives( modelFilePath ) )
		return {};

	return FindNextToModelExact( modelFilePath, relativePath );
}

fs::path FindDataFile( const std::string& relativePath )
{
	if( GamePath( relativePath ).empty() )
		return {};

	const std::vector<std::string> names{ relativePath };
	const auto& dataDir = GetDataDir();

	if( auto file = FindInDir( dataDir, names ); !file.empty() )
		return file;

	for( const auto& root : GetArchiveRoots() )
	{
		if( auto file = FindInDir( dataDir / fs::u8path( root ), names ); !file.empty() )
			return file;
	}

	return {};
}

fs::path FindArchiveFile( const std::string& relativePath )
{
	auto& archives = CGameArchives::Instance();

	if( relativePath.empty() || !archives.IsMounted() )
		return {};

	if( const auto file = archives.ResolveGameFile( relativePath ); !file.empty() )
		return fs::u8path( file );

	return {};
}

fs::path ResolveFile( const std::string& modelFilePath, const std::string& relativePath )
{
	if( relativePath.empty() )
		return {};

	//A texture name can be cp949 bytes (v_m134.mdl): only the archives know such a name.
	const bool bArchivesOnly = IsOpenedFromArchives( modelFilePath ) || !csoarc::GameArchives::IsUtf8( relativePath );

	//The whole chain for the name first, then the whole chain for its plain twin: an encrypted file anywhere
	//(even in the archives) wins over a plain one.
	for( const auto& name : NamesToTry( relativePath ) )
	{
		if( !bArchivesOnly )
		{
			if( auto file = FindFileNextToModel( modelFilePath, name ); !file.empty() )
				return file;

			if( auto file = FindDataFile( name ); !file.empty() )
				return file;
		}

		if( auto file = FindArchiveFile( name ); !file.empty() )
			return file;
	}

	return {};
}
}
