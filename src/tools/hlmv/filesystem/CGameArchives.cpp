#include <chrono>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <system_error>

#include "shared/Logging.h"

#include "CGameArchives.h"

namespace filesystem
{
namespace
{
namespace fs = std::filesystem;

std::string ToLowerAscii( std::string s )
{
	for( auto& c : s )
	{
		if( c >= 'A' && c <= 'Z' )
			c = static_cast<char>( c - 'A' + 'a' );
	}

	return s;
}

/**
*	Absolute path in one spelling (long names instead of 8.3 short names, as the system temp folder often is).
*/
fs::path Canonical( const std::string& szPath )
{
	std::error_code error;

	auto path = fs::weakly_canonical( fs::u8path( szPath ), error );

	if( error )
		path = fs::absolute( fs::u8path( szPath ), error );

	return path.lexically_normal();
}

/**
*	path relative to base, '/'-separated, or empty if path is not inside base.
*/
std::string RelativeInside( const std::string& szPath, const std::string& szBase )
{
	if( szPath.empty() || szBase.empty() )
		return {};

	const auto path = Canonical( szPath );
	const auto base = Canonical( szBase );

	const auto relative = path.lexically_relative( base );

	if( relative.empty() || *relative.begin() == ".." || relative == "." )
		return {};

	return relative.generic_u8string();
}

bool WriteWholeFile( const fs::path& path, const std::vector<uint8_t>& data )
{
	std::error_code error;
	fs::create_directories( path.parent_path(), error );

	auto temp = path;
	temp += ".part";

	{
		std::ofstream stream( temp, std::ios::binary | std::ios::trunc );

		if( !stream )
			return false;

		stream.write( reinterpret_cast<const char*>( data.data() ), static_cast<std::streamsize>( data.size() ) );

		if( !stream )
			return false;
	}

	fs::rename( temp, path, error );

	if( error )
	{
		fs::remove( temp, error );
		return false;
	}

	return true;
}
}

CGameArchives& CGameArchives::Instance()
{
	static CGameArchives instance;
	return instance;
}

bool CGameArchives::IsInstallRoot( const std::string& szDir )
{
	return !szDir.empty() && csoarc::GameArchives::IsInstallRoot( szDir );
}

std::vector<std::string> CGameArchives::ListLocales( const std::string& szDir )
{
	if( szDir.empty() )
		return {};

	return csoarc::GameArchives::ListLocales( szDir );
}

bool CGameArchives::Mount( const std::string& szInstallRoot, const std::string& szLocale )
{
	const auto locale = ToLowerAscii( szLocale );

	if( m_Archives.IsMounted() && m_szRoot == szInstallRoot && m_szLocale == locale )
		return true;

	Unmount();

	const auto start = std::chrono::steady_clock::now();

	if( !m_Archives.Mount( szInstallRoot, locale ) )
	{
		Warning( "Game archives: nothing could be mounted from \"%s\"\n", szInstallRoot.c_str() );

		for( const auto& message : m_Archives.Messages() )
			Warning( "Game archives: %s\n", message.c_str() );

		return false;
	}

	m_szRoot = szInstallRoot;
	m_szLocale = locale;

	//One cache per install and locale: the same archive path can hold different data in another install.
	uint64_t hash = 1469598103934665603ull;

	for( const unsigned char c : ToLowerAscii( fs::u8path( szInstallRoot ).lexically_normal().generic_u8string() ) + "|" + locale )
		hash = ( hash ^ c ) * 1099511628211ull;

	char szHash[ 17 ];
	std::snprintf( szHash, sizeof( szHash ), "%016llx", static_cast<unsigned long long>( hash ) );

	std::error_code error;
	m_szCacheDir = ( Canonical( fs::temp_directory_path( error ).u8string() ) / "CSOMV-archives" / szHash ).u8string();

	size_t packageEntries = 0, narEntries = 0;

	for( const auto& package : m_Archives.Packages() )
		packageEntries += package->Entries().size();

	for( const auto& nar : m_Archives.Nars() )
		narEntries += nar->Entries().size();

	const auto ms = std::chrono::duration_cast<std::chrono::milliseconds>( std::chrono::steady_clock::now() - start ).count();

	Message( "Game archives: mounted \"%s\"%s%s in %lld ms: %zu packages (%zu files), %zu NARs (%zu files); cache \"%s\"\n",
		szInstallRoot.c_str(), locale.empty() ? "" : ", locale ", locale.c_str(), static_cast<long long>( ms ),
		m_Archives.Packages().size(), packageEntries, m_Archives.Nars().size(), narEntries, m_szCacheDir.c_str() );

	for( const auto& message : m_Archives.Messages() )
		Warning( "Game archives: %s\n", message.c_str() );

	return true;
}

void CGameArchives::Unmount()
{
	if( m_Archives.IsMounted() )
		Message( "Game archives: unmounted \"%s\"\n", m_szRoot.c_str() );

	m_Archives.Unmount();
	m_szRoot.clear();
	m_szLocale.clear();
	m_szCacheDir.clear();
}

std::string CGameArchives::GetArchivePathOfCacheFile( const std::string& szPath ) const
{
	if( !IsMounted() )
		return {};

	return RelativeInside( szPath, m_szCacheDir );
}

bool CGameArchives::IsInDataDir( const std::string& szPath ) const
{
	return IsMounted() && !RelativeInside( szPath, m_Archives.DataDir() ).empty();
}

std::string CGameArchives::CachePathOf( const std::string& szArchivePath ) const
{
	std::string szName = szArchivePath;

	//A name stored as cp949 bytes gets those bytes as %XX.
	if( !csoarc::GameArchives::IsUtf8( szArchivePath ) )
	{
		szName.clear();

		for( const unsigned char c : szArchivePath )
		{
			char szByte[ 4 ];
			std::snprintf( szByte, sizeof( szByte ), c < 0x80 ? "%c" : "%%%02X", c );
			szName += szByte;
		}
	}

	return ( fs::u8path( m_szCacheDir ) / fs::u8path( szName ) ).lexically_normal().u8string();
}

std::string CGameArchives::Extract( const csoarc::FoundFile& file, const std::string& szCachePath, bool bForce )
{
	if( file.source == csoarc::FoundFile::Source::Disk )
		return file.archivePath;

	const auto path = fs::u8path( szCachePath );

	std::error_code error;

	if( !bForce && fs::is_regular_file( path, error ) && fs::file_size( path, error ) == file.size && !error )
		return szCachePath;

	std::vector<uint8_t> data;

	if( !m_Archives.Read( file, data ) )
	{
		Warning( "Game archives: could not read \"%s\"\n", file.archivePath.c_str() );
		return {};
	}

	if( !WriteWholeFile( path, data ) )
	{
		Warning( "Game archives: could not write \"%s\"\n", szCachePath.c_str() );
		return {};
	}

	return szCachePath;
}

std::string CGameArchives::ResolveGameFile( const std::string& szRelativeName, bool bIncludeDisk )
{
	csoarc::FoundFile file;

	if( !IsMounted() || !m_Archives.Find( szRelativeName, file, bIncludeDisk ) )
		return {};

	return Extract( file, CachePathOf( file.archivePath ), false );
}

std::string CGameArchives::ExtractArchivePath( const std::string& szArchivePath )
{
	csoarc::FoundFile file;

	if( !IsMounted() || !m_Archives.FindArchivePath( szArchivePath, file ) )
		return {};

	return Extract( file, CachePathOf( file.archivePath ), false );
}

std::string CGameArchives::PrepareModel( const std::string& szArchivePath )
{
	csoarc::FoundFile model;

	if( !IsMounted() || !m_Archives.FindArchivePath( szArchivePath, model ) )
		return {};

	const auto modelPath = Extract( model, CachePathOf( model.archivePath ), true );

	if( modelPath.empty() )
		return {};

	//The game opens these by name through its file system (Mod_LoadModel), so they are looked up like any game file.
	const auto archivePath = fs::u8path( model.archivePath );
	const auto extension = archivePath.extension().u8string();
	auto archiveBase = archivePath;
	archiveBase.replace_extension();

	auto relativeBase = fs::u8path( m_Archives.RelativeName( model.archivePath ) );
	relativeBase.replace_extension();

	const auto cacheDir = fs::u8path( modelPath ).parent_path();
	const auto stem = archiveBase.filename().u8string();

	//Returns false when the sibling does not exist (its stale cache copy is then removed).
	const auto extractSibling = [ & ]( const std::string& szSuffix ) -> bool
	{
		csoarc::FoundFile file;

		const bool bFound = relativeBase.empty()
			? m_Archives.FindArchivePath( archiveBase.generic_u8string() + szSuffix, file )
			: m_Archives.Find( relativeBase.generic_u8string() + szSuffix, file );

		const auto target = cacheDir / fs::u8path( stem + szSuffix );

		if( !bFound )
		{
			std::error_code error;
			fs::remove( target, error );
			return false;
		}

		if( file.source == csoarc::FoundFile::Source::Disk )
		{
			std::error_code error;
			fs::copy_file( fs::u8path( file.archivePath ), target, fs::copy_options::overwrite_existing, error );
			return !error;
		}

		return !Extract( file, target.u8string(), true ).empty();
	};

	extractSibling( "T" + extension );

	for( int i = 1; i <= 99; ++i )
	{
		char szSuffix[ 16 ];
		std::snprintf( szSuffix, sizeof( szSuffix ), "%02d", i );

		if( !extractSibling( szSuffix + extension ) )
			break;
	}

	for( int i = 1; i <= 256; ++i )
	{
		if( !extractSibling( std::to_string( i ) + ".seq" ) )
			break;
	}

	return modelPath;
}
}
