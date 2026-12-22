#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <map>
#include <set>
#include <tuple>
#include <unordered_map>
#include <unordered_set>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <Windows.h>
#endif

#include "csoarchive/game_archives.h"

#include "filesystem/DataLookup.h"

#include "utility/Json.h"

#include "CSOGameTables.h"

namespace cso
{
namespace
{
const std::uint32_t TEA_KEY[ 4 ] =
{
	static_cast<std::uint32_t>( -1283120899 ), 1597040479u, static_cast<std::uint32_t>( -487888928 ), static_cast<std::uint32_t>( -60316383 )
};

const std::uint32_t TEA_DELTA = 0x9E3779B9u;

std::string ToLower( std::string value )
{
	std::transform( value.begin(), value.end(), value.begin(), []( unsigned char c ) { return static_cast<char>( std::tolower( c ) ); } );
	return value;
}

std::string Trim( const std::string& value )
{
	const char* const pszSpaces = " \t\n\v\f\r";

	const auto begin = value.find_first_not_of( pszSpaces );

	if( begin == std::string::npos )
		return {};

	return value.substr( begin, value.find_last_not_of( pszSpaces ) - begin + 1 );
}

bool IsDigits( const std::string& value )
{
	return !value.empty() && std::all_of( value.begin(), value.end(), []( unsigned char c ) { return c >= '0' && c <= '9'; } );
}

/**
*	Python's value.lstrip( '-' ).isdigit().
*/
bool IsSignedDigits( const std::string& value )
{
	return IsDigits( value.substr( std::min( value.find_first_not_of( '-' ), value.size() ) ) );
}

int ToInt( const std::string& value )
{
	return static_cast<int>( std::strtol( value.c_str(), nullptr, 10 ) );
}

void AppendUtf8( std::string& out, std::uint32_t cp )
{
	if( cp < 0x80 )
		out += static_cast<char>( cp );
	else if( cp < 0x800 )
	{
		out += static_cast<char>( 0xC0 | ( cp >> 6 ) );
		out += static_cast<char>( 0x80 | ( cp & 0x3F ) );
	}
	else if( cp < 0x10000 )
	{
		out += static_cast<char>( 0xE0 | ( cp >> 12 ) );
		out += static_cast<char>( 0x80 | ( ( cp >> 6 ) & 0x3F ) );
		out += static_cast<char>( 0x80 | ( cp & 0x3F ) );
	}
	else
	{
		out += static_cast<char>( 0xF0 | ( cp >> 18 ) );
		out += static_cast<char>( 0x80 | ( ( cp >> 12 ) & 0x3F ) );
		out += static_cast<char>( 0x80 | ( ( cp >> 6 ) & 0x3F ) );
		out += static_cast<char>( 0x80 | ( cp & 0x3F ) );
	}
}

std::string Utf16ToUtf8( const std::uint8_t* pData, std::size_t uiSize, bool bBigEndian )
{
	std::string out;
	out.reserve( uiSize / 2 );

	auto unit = [ & ]( std::size_t i ) -> std::uint32_t
	{
		return bBigEndian ? ( pData[ i ] << 8 ) | pData[ i + 1 ] : pData[ i ] | ( pData[ i + 1 ] << 8 );
	};

	for( std::size_t i = 0; i + 1 < uiSize; i += 2 )
	{
		std::uint32_t cp = unit( i );

		if( cp >= 0xD800 && cp <= 0xDBFF && i + 3 < uiSize && unit( i + 2 ) >= 0xDC00 && unit( i + 2 ) <= 0xDFFF )
		{
			cp = 0x10000 + ( ( cp - 0xD800 ) << 10 ) + ( unit( i + 2 ) - 0xDC00 );
			i += 2;
		}
		else if( cp >= 0xD800 && cp <= 0xDFFF )
			cp = 0xFFFD;

		AppendUtf8( out, cp );
	}

	return out;
}

std::string Cp949ToUtf8( const char* pData, std::size_t uiSize )
{
#ifdef _WIN32
	if( uiSize == 0 )
		return {};

	const int iWide = MultiByteToWideChar( 949, 0, pData, static_cast<int>( uiSize ), nullptr, 0 );

	if( iWide > 0 )
	{
		std::wstring wide( iWide, L'\0' );
		MultiByteToWideChar( 949, 0, pData, static_cast<int>( uiSize ), wide.data(), iWide );

		const int iUtf8 = WideCharToMultiByte( CP_UTF8, 0, wide.data(), iWide, nullptr, 0, nullptr, nullptr );

		if( iUtf8 > 0 )
		{
			std::string out( iUtf8, '\0' );
			WideCharToMultiByte( CP_UTF8, 0, wide.data(), iWide, out.data(), iUtf8, nullptr, nullptr );
			return out;
		}
	}
#endif
	//Elsewhere the bytes are kept: the fields the viewer uses (ids, resource and item names) are ASCII.
	return std::string( pData, uiSize );
}

/**
*	Python's \s in a str pattern, for the characters that occur in the game's text files.
*/
bool IsRegexSpace( unsigned char c )
{
	return c == ' ' || ( c >= '\t' && c <= '\r' ) || ( c >= 0x1C && c <= 0x1F );
}

/**
*	The pairs '"key"<spaces>"value"' of a localization file, found like gen_skin_configs.py
*	(re.findall( r'"([^"\r\n]+)"\s+"([^"\r\n]*)"' ), keys lowercased, the last of a key kept).
*	Only keys starting with pszKeyPrefix (lowercase) are kept.
*/
std::unordered_map<std::string, std::string> ParseLocalization( const std::string& text, const char* pszKeyPrefix )
{
	std::unordered_map<std::string, std::string> result;

	const std::size_t uiPrefixLength = std::strlen( pszKeyPrefix );
	const std::size_t uiSize = text.size();

	auto quotedEnd = [ & ]( std::size_t pos ) -> std::size_t
	{
		//pos is after the opening quote; returns the position of the closing quote or npos.
		for( ; pos < uiSize; ++pos )
		{
			const char c = text[ pos ];

			if( c == '"' )
				return pos;

			if( c == '\r' || c == '\n' )
				return std::string::npos;
		}

		return std::string::npos;
	};

	for( std::size_t pos = 0; pos < uiSize; )
	{
		pos = text.find( '"', pos );

		if( pos == std::string::npos )
			break;

		const std::size_t keyBegin = pos + 1;
		const std::size_t keyEnd = quotedEnd( keyBegin );

		if( keyEnd == std::string::npos || keyEnd == keyBegin )
		{
			++pos;
			continue;
		}

		std::size_t valueQuote = keyEnd + 1;

		while( valueQuote < uiSize && IsRegexSpace( static_cast<unsigned char>( text[ valueQuote ] ) ) )
			++valueQuote;

		if( valueQuote == keyEnd + 1 || valueQuote >= uiSize || text[ valueQuote ] != '"' )
		{
			++pos;
			continue;
		}

		const std::size_t valueEnd = quotedEnd( valueQuote + 1 );

		if( valueEnd == std::string::npos )
		{
			++pos;
			continue;
		}

		std::string key = ToLower( text.substr( keyBegin, keyEnd - keyBegin ) );

		if( key.compare( 0, uiPrefixLength, pszKeyPrefix ) == 0 )
			result[ std::move( key ) ] = text.substr( valueQuote + 1, valueEnd - valueQuote - 1 );

		pos = valueEnd + 1;
	}

	return result;
}

/**
*	A table file: data/<name>, data/<archive root>/<name> (filesystem::FindDataFile), then the archives (if mounted).
*	An encrypted name (".cso", ".jsoo") has top priority: its plain twin (".csv", ".json") is only read when the
*	encrypted file is in neither the data folder nor the archives. What is read from an encrypted file is decrypted
*	(DecryptTable), so data is always plain.
*	@param pSource Set to what was read: the path in the viewer's data folder, or the game name read from the archives.
*/
bool ReadGameFile( const csoarc::GameArchives& archives, const std::string& name, std::vector<std::uint8_t>& data,
	std::string* pSource = nullptr )
{
	data.clear();

	std::vector<std::string> names{ name };

	if( auto plain = filesystem::GetPlainFileName( name ); !plain.empty() )
		names.push_back( std::move( plain ) );

	std::string source;

	for( const auto& candidate : names )
	{
		if( const auto file = filesystem::FindDataFile( candidate ); !file.empty() )
		{
			std::ifstream stream( file, std::ios::in | std::ios::binary );

			if( stream.is_open() )
			{
				data.assign( std::istreambuf_iterator<char>( stream ), std::istreambuf_iterator<char>() );

				if( !data.empty() )
				{
					source = file.u8string();
					break;
				}
			}
		}

		if( archives.ReadFile( candidate, data ) && !data.empty() )
		{
			source = candidate;
			break;
		}

		data.clear();
	}

	if( data.empty() )
		return false;

	if( filesystem::IsEncryptedFileName( source ) )
		DecryptTable( data );

	if( pSource )
		*pSource = source;

	return !data.empty();
}

/**
*	A game file (or its plain twin) exists in the viewer's data folder or the archives.
*/
bool GameFileExists( const csoarc::GameArchives& archives, const std::string& name )
{
	if( !filesystem::FindDataFile( name ).empty() || archives.Exists( name ) )
		return true;

	const auto plain = filesystem::GetPlainFileName( name );

	return !plain.empty() && ( !filesystem::FindDataFile( plain ).empty() || archives.Exists( plain ) );
}

/**
*	Steam-style language name of a locale, as in resource/cso_<language>.txt. Only "kr" was checked.
*/
const char* LanguageOfLocale( const std::string& locale )
{
	static const struct { const char* pszLocale; const char* pszLanguage; } LANGUAGES[] =
	{
		{ "kr", "koreana" }, { "na", "english" }, { "tw", "tchinese" }, { "cn", "schinese" }, { "jp", "japanese" },
	};

	for( const auto& language : LANGUAGES )
	{
		if( locale == language.pszLocale )
			return language.pszLanguage;
	}

	return nullptr;
}

/**
*	Item names and display titles: resource/Item.csv and resource/cso_<language>.txt of the install's locale.
*/
struct ItemNames
{
	std::unordered_map<int, std::vector<std::string>> byId;
	std::unordered_map<std::string, std::vector<std::string>> classes;	//!< Lowercase class name -> first "Class" row.
	std::unordered_map<std::string, std::string> titles;				//!< Lowercase "cso_item_name_<name>" -> title.
	std::string languageFile;											//!< Empty if no title was read.
	std::string itemSource;												//!< Item.csv in data/, if read from there.
	std::string languageSource;											//!< The language file in data/, if read from there.

	void Load( const csoarc::GameArchives& archives )
	{
		std::vector<std::uint8_t> data;

		if( ReadGameFile( archives, "resource/Item.csv", data, &itemSource ) )
		{
			for( auto& row : ParseCsv( DecodeGameText( data.data(), data.size() ) ) )
			{
				if( row.size() < 6 || !IsSignedDigits( row[ 0 ] ) )
					continue;

				if( row[ 3 ] == "Class" )
					classes.emplace( ToLower( row[ 2 ] ), row );

				byId[ ToInt( row[ 0 ] ) ] = std::move( row );
			}
		}

		if( const char* pszLanguage = LanguageOfLocale( ToLower( archives.Locale() ) ) )
			languageFile = std::string( "resource/cso_" ) + pszLanguage + ".txt";

		//Unknown locale or no such file: the first resource/cso_*.txt of the locale's folder.
		if( ( languageFile.empty() || !GameFileExists( archives, languageFile ) ) && !archives.Locale().empty() )
		{
			const std::string localePrefix = "lstrike/locale_" + ToLower( archives.Locale() ) + "/resource/cso_";
			std::vector<std::string> languageFiles;

			archives.ForEachEntry( [ & ]( const csoarc::FoundFile& file )
			{
				const std::string path = ToLower( file.archivePath );

				if( path.compare( 0, localePrefix.size(), localePrefix ) == 0
					&& path.size() > 4 && path.compare( path.size() - 4, 4, ".txt" ) == 0 && path.find( '/', localePrefix.size() ) == std::string::npos )
				{
					languageFiles.push_back( "resource/" + path.substr( localePrefix.size() - 4 ) );
				}
			} );

			if( !languageFiles.empty() )
			{
				std::sort( languageFiles.begin(), languageFiles.end() );
				languageFile = languageFiles.front();
			}
		}

		if( !languageFile.empty() && ReadGameFile( archives, languageFile, data, &languageSource ) )
			titles = ParseLocalization( DecodeGameText( data.data(), data.size() ), "cso_item_name_" );

		if( titles.empty() )
		{
			languageFile.clear();
			languageSource.clear();
		}
	}

	const std::vector<std::string>* Find( int iId ) const
	{
		const auto it = byId.find( iId );
		return it != byId.end() ? &it->second : nullptr;
	}

	std::string TitleOf( const std::vector<std::string>* pRow ) const
	{
		if( !pRow )
			return {};

		const auto it = titles.find( ToLower( "CSO_Item_Name_" + ( *pRow )[ 1 ] ) );
		return it != titles.end() ? it->second : std::string{};
	}

	std::string Describe() const
	{
		const std::string item = itemSource.empty() ? std::string( "resource/Item.csv" ) : itemSource;
		const std::string language = languageSource.empty() ? languageFile : languageSource;

		return item + ( language.empty() ? std::string{} : ", " + language );
	}
};
}

void DecryptTable( std::vector<std::uint8_t>& data )
{
	for( std::size_t block = 0; block + 8 <= data.size(); block += 8 )
	{
		std::uint8_t* p = data.data() + block;

		std::uint32_t y = p[ 0 ] | ( p[ 1 ] << 8 ) | ( p[ 2 ] << 16 ) | ( static_cast<std::uint32_t>( p[ 3 ] ) << 24 );
		std::uint32_t z = p[ 4 ] | ( p[ 5 ] << 8 ) | ( p[ 6 ] << 16 ) | ( static_cast<std::uint32_t>( p[ 7 ] ) << 24 );
		std::uint32_t sum = TEA_DELTA * 32;

		for( int round = 0; round < 32; ++round )
		{
			z -= ( ( sum + y ) ^ ( ( y << 4 ) + TEA_KEY[ 2 ] ) ^ ( ( y >> 5 ) + TEA_KEY[ 3 ] ) );
			y -= ( ( sum + z ) ^ ( ( z << 4 ) + TEA_KEY[ 0 ] ) ^ ( ( z >> 5 ) + TEA_KEY[ 1 ] ) );
			sum -= TEA_DELTA;
		}

		for( int i = 0; i < 4; ++i )
		{
			p[ i ] = static_cast<std::uint8_t>( y >> ( 8 * i ) );
			p[ 4 + i ] = static_cast<std::uint8_t>( z >> ( 8 * i ) );
		}
	}

	while( !data.empty() && data.back() == 0 )
		data.pop_back();
}

std::vector<std::vector<std::string>> ParseCsv( const std::string& text )
{
	std::vector<std::vector<std::string>> rows;

	std::vector<std::string> row;
	std::string field;
	bool bInQuotes = false;
	bool bFieldStart = true;	//No character of the current field read yet (a quote here opens a quoted field).
	bool bRowStarted = false;

	auto endField = [ & ]()
	{
		row.push_back( std::move( field ) );
		field.clear();
		bFieldStart = true;
	};

	auto endRow = [ & ]()
	{
		//An empty line is an empty row in Python's reader.
		if( bRowStarted )
			endField();

		rows.push_back( std::move( row ) );
		row.clear();
		bRowStarted = false;
		bFieldStart = true;
	};

	for( std::size_t i = 0; i < text.size(); ++i )
	{
		const char c = text[ i ];

		if( bInQuotes )
		{
			if( c == '"' )
			{
				if( i + 1 < text.size() && text[ i + 1 ] == '"' )
				{
					field += '"';
					++i;
				}
				else
					bInQuotes = false;
			}
			else
				field += c;

			continue;
		}

		if( c == '\r' || c == '\n' )
		{
			endRow();

			if( c == '\r' && i + 1 < text.size() && text[ i + 1 ] == '\n' )
				++i;

			continue;
		}

		bRowStarted = true;

		if( c == ',' )
			endField();
		else if( c == '"' && bFieldStart )
		{
			bInQuotes = true;
			bFieldStart = false;
		}
		else
		{
			field += c;
			bFieldStart = false;
		}
	}

	if( bRowStarted || bInQuotes )
	{
		bRowStarted = true;
		endRow();
	}

	return rows;
}

std::string DecodeGameText( const std::uint8_t* pData, std::size_t uiSize )
{
	if( uiSize >= 2 && pData[ 0 ] == 0xFF && pData[ 1 ] == 0xFE )
		return Utf16ToUtf8( pData + 2, uiSize - 2, false );

	if( uiSize >= 2 && pData[ 0 ] == 0xFE && pData[ 1 ] == 0xFF )
		return Utf16ToUtf8( pData + 2, uiSize - 2, true );

	if( uiSize >= 3 && pData[ 0 ] == 0xEF && pData[ 1 ] == 0xBB && pData[ 2 ] == 0xBF )
		return std::string( reinterpret_cast<const char*>( pData ) + 3, uiSize - 3 );

	return Cp949ToUtf8( reinterpret_cast<const char*>( pData ), uiSize );
}

bool LoadCharacterHandsTable( const csoarc::GameArchives& archives, const std::vector<HandTextureType>& types, CharacterHandsTable& table )
{
	table = {};

	//tattoo.cso (TEA), or the plain tattoo.csv where it is missing; ReadGameFile decrypts.
	std::vector<std::uint8_t> data;
	std::string tattooFile;

	if( !ReadGameFile( archives, "gfx/tattoo/tattoo.cso", data, &tattooFile ) )
		return false;

	const auto tattooRows = ParseCsv( DecodeGameText( data.data(), data.size() ) );

	//Which gfx/tattoo/<resource>_<type>.tga/.dds exist.
	std::unordered_map<std::string, std::unordered_set<std::string>> tattooFiles;

	archives.ForEachEntry( [ & ]( const csoarc::FoundFile& file )
	{
		const std::string path = ToLower( file.archivePath );

		const auto dir = path.find( "gfx/tattoo/" );

		if( dir == std::string::npos )
			return;

		std::string name = path.substr( dir + 11 );

		if( name.find( '/' ) != std::string::npos || name.size() < 4 )
			return;

		const std::string extension = name.substr( name.size() - 4 );

		if( extension != ".tga" && extension != ".dds" )
			return;

		name.resize( name.size() - 4 );

		for( const auto& type : types )
		{
			const std::string suffix = "_" + ToLower( type.type );

			if( name.size() > suffix.size() && name.compare( name.size() - suffix.size(), suffix.size(), suffix ) == 0 )
			{
				tattooFiles[ name.substr( 0, name.size() - suffix.size() ) ].insert( type.type );
				break;
			}
		}
	} );

	ItemNames items;
	items.Load( archives );

	std::vector<CharacterHands> characters, tattoos;

	for( const auto& row : tattooRows )
	{
		if( row.size() < 3 || !IsSignedDigits( Trim( row[ 0 ] ) ) )
			continue;

		CharacterHands entry;

		entry.iId = ToInt( Trim( row[ 0 ] ) );
		entry.resource = Trim( row[ 1 ] );
		entry.bTattooAble = Trim( row[ 2 ] ) == "1";

		const std::vector<std::string>* pItem = nullptr;

		if( entry.iId > 0 )
		{
			pItem = items.Find( entry.iId );
		}
		else
		{
			std::string lower = ToLower( entry.resource );
			auto it = items.classes.find( lower );

			//Team variants ("...ct", "...tr") share the class of their base name.
			if( it == items.classes.end() && lower.size() >= 2
				&& ( lower.compare( lower.size() - 2, 2, "ct" ) == 0 || lower.compare( lower.size() - 2, 2, "tr" ) == 0 ) )
			{
				it = items.classes.find( lower.substr( 0, lower.size() - 2 ) );
			}

			if( it != items.classes.end() )
				pItem = &it->second;
		}

		if( pItem )
		{
			entry.name = ( *pItem )[ 1 ];
			entry.title = items.TitleOf( pItem );
		}

		if( const auto it = tattooFiles.find( ToLower( entry.resource ) ); it != tattooFiles.end() )
		{
			for( const auto& type : types )
			{
				if( it->second.count( type.type ) )
					entry.files.push_back( type.type );
			}
		}

		if( entry.resource.empty() )
			continue;

		if( entry.iId < 0 )
			characters.push_back( std::move( entry ) );
		else if( entry.iId > 0 )
			tattoos.push_back( std::move( entry ) );
	}

	table.types = types;
	table.entries = std::move( characters );
	table.entries.insert( table.entries.end(), std::make_move_iterator( tattoos.begin() ), std::make_move_iterator( tattoos.end() ) );

	table.file = "game tables: " + tattooFile + ", " + items.Describe();

	return !table.entries.empty();
}

const std::vector<WeaponPaint>* WeaponPaintTable::Find( const std::string& modelFileName ) const
{
	const auto slash = modelFileName.find_last_of( "/\\" );
	const auto it = models.find( ToLower( slash != std::string::npos ? modelFileName.substr( slash + 1 ) : modelFileName ) );

	return it != models.end() ? &it->second : nullptr;
}

bool LoadWeaponPaintTable( const csoarc::GameArchives& archives, WeaponPaintTable& table )
{
	table = {};

	static const char WEAPON_PAINT_TABLE[] = "resource/WeaponPaint/WeaponPaint_Texture.csv";

	std::vector<std::uint8_t> data;
	std::string tableSource;

	if( !ReadGameFile( archives, WEAPON_PAINT_TABLE, data, &tableSource ) )
		return false;

	auto rows = ParseCsv( DecodeGameText( data.data(), data.size() ) );

	//The first row is the header.
	if( !rows.empty() )
		rows.erase( rows.begin() );

	ItemNames items;
	items.Load( archives );

	//The game keys its table by (model file name, texture index, paint item id) (hw.dll sub_1806FD0F0); the first row
	//of a key is kept. Per model: paint id -> textures in row order.
	std::set<std::tuple<std::string, int, int>> seen;
	std::unordered_map<std::string, std::map<int, std::vector<WeaponPaintTexture>>> models;

	for( const auto& row : rows )
	{
		if( row.size() < 4 || !IsDigits( Trim( row[ 1 ] ) ) || !IsDigits( Trim( row[ 2 ] ) ) )
			continue;

		const std::string model = ToLower( Trim( row[ 0 ] ) );
		const int iIndex = ToInt( Trim( row[ 1 ] ) );
		const int iPaint = ToInt( Trim( row[ 2 ] ) );

		if( !seen.emplace( model, iIndex, iPaint ).second )
			continue;

		WeaponPaintTexture texture;

		texture.iIndex = iIndex;
		texture.file = Trim( row[ 3 ] );

		models[ model ][ iPaint ].push_back( std::move( texture ) );
	}

	for( auto& [ model, paints ] : models )
	{
		auto& entries = table.models[ model ];
		entries.reserve( paints.size() );

		for( auto& [ iPaint, textures ] : paints )
		{
			WeaponPaint paint;

			paint.iId = iPaint;

			if( const auto* pItem = items.Find( iPaint ) )
			{
				paint.name = ( *pItem )[ 1 ];
				paint.title = items.TitleOf( pItem );
			}

			paint.textures = std::move( textures );
			entries.push_back( std::move( paint ) );
		}
	}

	table.file = "game tables: " + ( tableSource.empty() ? std::string( WEAPON_PAINT_TABLE ) : tableSource ) + ", " + items.Describe();

	return !table.models.empty();
}

bool LoadWeaponItemTable( const csoarc::GameArchives& archives, WeaponItemTable& table )
{
	table = {};

	ItemNames items;
	items.Load( archives );

	//Columns: ;ID, Name, recourcename, ClassName, Category, InGameID. Some InGameIDs have several rows: lowest ;ID wins.
	std::map<int, const std::vector<std::string>*> rows;

	for( const auto& [ iId, row ] : items.byId )
		rows.emplace( iId, &row );

	for( const auto& [ iId, pRow ] : rows )
	{
		const auto& row = *pRow;

		if( row[ 3 ] != "Equipment" || !IsSignedDigits( Trim( row[ 5 ] ) ) )
			continue;

		const int iInGameId = ToInt( Trim( row[ 5 ] ) );

		if( iInGameId <= 0 )
			continue;

		//Name and title from the lowest ;ID; every ;ID is kept (WeaponPaint_ItemID.csv lists item numbers).
		auto it = table.byInGameId.find( iInGameId );

		if( it == table.byInGameId.end() )
		{
			const std::string category = Trim( row[ 4 ] );
			it = table.byInGameId.emplace( iInGameId, WeaponItem{ row[ 1 ], items.TitleOf( pRow ), {},
				IsSignedDigits( category ) ? ToInt( category ) : 0 } ).first;
		}

		it->second.itemIds.push_back( iId );
	}

	table.file = "game tables: " + items.Describe();

	return !table.byInGameId.empty();
}

bool WeaponPaintItemTable::Allows( const std::vector<int>& itemIds, const int iPaint ) const
{
	for( const int iItem : itemIds )
	{
		const auto it = paintsByItemId.find( iItem );

		if( it != paintsByItemId.end() && std::find( it->second.begin(), it->second.end(), iPaint ) != it->second.end() )
			return true;
	}

	return false;
}

bool LoadWeaponPaintItemTable( const csoarc::GameArchives& archives, WeaponPaintItemTable& table )
{
	table = {};

	static const char WEAPON_PAINT_ITEM_TABLE[] = "resource/WeaponPaint/WeaponPaint_ItemID.csv";

	std::vector<std::uint8_t> data;
	std::string tableSource;

	if( !ReadGameFile( archives, WEAPON_PAINT_ITEM_TABLE, data, &tableSource ) )
		return false;

	//";weaponItemId,weaponPaintItemIdList": weapon item number, then its paint item numbers.
	for( const auto& row : ParseCsv( DecodeGameText( data.data(), data.size() ) ) )
	{
		if( row.empty() || !IsDigits( Trim( row[ 0 ] ) ) )
			continue;

		auto& paints = table.paintsByItemId[ ToInt( Trim( row[ 0 ] ) ) ];

		for( size_t i = 1; i < row.size(); ++i )
		{
			if( !IsDigits( Trim( row[ i ] ) ) )
				continue;

			const int iPaint = ToInt( Trim( row[ i ] ) );
			paints.push_back( iPaint );
			table.listedPaints.insert( iPaint );
		}
	}

	table.file = "game table: " + ( tableSource.empty() ? std::string( WEAPON_PAINT_ITEM_TABLE ) : tableSource );

	return !table.paintsByItemId.empty();
}

namespace
{
/**
*	Reads a whole file, opened for reading only (GENERIC_READ, never write access) and shared for reading, writing and
*	deleting, so a game file (Bin/hw.dll) is never changed or locked, also while the game or its patcher runs.
*/
bool ReadWholeFile( const std::string& fileName, std::vector<std::uint8_t>& data )
{
	data.clear();

#ifdef _WIN32
	const int iWide = MultiByteToWideChar( CP_UTF8, 0, fileName.c_str(), -1, nullptr, 0 );

	if( iWide <= 0 )
		return false;

	std::wstring wide( static_cast<std::size_t>( iWide ), L'\0' );
	MultiByteToWideChar( CP_UTF8, 0, fileName.c_str(), -1, wide.data(), iWide );

	const HANDLE hFile = CreateFileW( wide.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr,
		OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL | FILE_FLAG_SEQUENTIAL_SCAN, nullptr );

	if( hFile == INVALID_HANDLE_VALUE )
		return false;

	LARGE_INTEGER size;
	bool bRead = GetFileSizeEx( hFile, &size ) && size.QuadPart >= 0 && size.QuadPart < ( 1LL << 31 );

	if( bRead )
	{
		data.resize( static_cast<std::size_t>( size.QuadPart ) );

		std::size_t uiDone = 0;

		while( bRead && uiDone < data.size() )
		{
			DWORD dwRead = 0;
			const DWORD dwWant = static_cast<DWORD>( std::min<std::size_t>( data.size() - uiDone, 1u << 24 ) );
			bRead = ReadFile( hFile, data.data() + uiDone, dwWant, &dwRead, nullptr ) && dwRead > 0;
			uiDone += dwRead;
		}
	}

	CloseHandle( hFile );

	if( !bRead )
		data.clear();

	return bRead;
#else
	std::ifstream stream( fileName, std::ios::in | std::ios::binary );

	if( !stream )
		return false;

	data.assign( std::istreambuf_iterator<char>( stream ), std::istreambuf_iterator<char>() );

	return true;
#endif
}

/**
*	The sections of a PE file, enough to turn RVAs into file offsets.
*/
class PeImage
{
public:
	explicit PeImage( const std::vector<std::uint8_t>& data )
		: m_Data( data )
	{
		if( data.size() < 0x40 || data[ 0 ] != 'M' || data[ 1 ] != 'Z' )
			return;

		const std::uint32_t uiPe = U32( 0x3C );

		if( uiPe + 24 > data.size() || std::memcmp( &data[ uiPe ], "PE\0\0", 4 ) != 0 )
			return;

		const unsigned int uiCount = U16( uiPe + 6 );
		const std::size_t uiFirst = uiPe + 24 + U16( uiPe + 20 );

		//Optional header: PE32+ keeps an 8-byte ImageBase at +24, PE32 a 4-byte one at +28.
		if( uiPe + 24 + 32 <= data.size() )
		{
			if( U16( uiPe + 24 ) == 0x20B )
				std::memcpy( &m_uiImageBase, &data[ uiPe + 24 + 24 ], 8 );
			else if( U16( uiPe + 24 ) == 0x10B )
				m_uiImageBase = U32( uiPe + 24 + 28 );
		}

		for( unsigned int i = 0; i < uiCount; ++i )
		{
			const std::size_t uiSection = uiFirst + i * 40;

			if( uiSection + 40 > data.size() )
				return;

			Section section;
			section.name.assign( reinterpret_cast<const char*>( &data[ uiSection ] ), strnlen( reinterpret_cast<const char*>( &data[ uiSection ] ), 8 ) );
			section.uiVirtualAddress = U32( uiSection + 12 );
			section.uiRawSize = U32( uiSection + 16 );
			section.uiRawOffset = U32( uiSection + 20 );

			if( static_cast<std::size_t>( section.uiRawOffset ) + section.uiRawSize > data.size() )
				continue;

			m_Sections.push_back( section );
		}
	}

	bool IsValid() const { return !m_Sections.empty(); }

	//!< The preferred load address of the optional header: absolute pointers in the image's data are relative to it.
	std::uint64_t ImageBase() const { return m_uiImageBase; }

	//!< File offset of an RVA with at least uiSize bytes behind it in the same section, else -1.
	std::int64_t ToOffset( const std::int64_t iRva, const std::size_t uiSize ) const
	{
		for( const auto& section : m_Sections )
		{
			if( iRva >= section.uiVirtualAddress && iRva + static_cast<std::int64_t>( uiSize ) <= static_cast<std::int64_t>( section.uiVirtualAddress ) + section.uiRawSize )
				return section.uiRawOffset + ( iRva - section.uiVirtualAddress );
		}

		return -1;
	}

	std::int64_t ToRva( const std::size_t uiOffset ) const
	{
		for( const auto& section : m_Sections )
		{
			if( uiOffset >= section.uiRawOffset && uiOffset < static_cast<std::size_t>( section.uiRawOffset ) + section.uiRawSize )
				return section.uiVirtualAddress + static_cast<std::int64_t>( uiOffset - section.uiRawOffset );
		}

		return -1;
	}

	struct Section
	{
		std::string name;
		std::uint32_t uiVirtualAddress = 0;
		std::uint32_t uiRawSize = 0;
		std::uint32_t uiRawOffset = 0;
	};

	const Section* Find( const char* pszName ) const
	{
		for( const auto& section : m_Sections )
		{
			if( section.name == pszName )
				return &section;
		}

		return nullptr;
	}

	std::uint32_t U32( const std::size_t uiOffset ) const
	{
		std::uint32_t uiValue;
		std::memcpy( &uiValue, &m_Data[ uiOffset ], 4 );
		return uiValue;
	}

	std::int32_t I32( const std::size_t uiOffset ) const { return static_cast<std::int32_t>( U32( uiOffset ) ); }

	unsigned int U16( const std::size_t uiOffset ) const { return m_Data[ uiOffset ] | ( m_Data[ uiOffset + 1 ] << 8 ); }

	const std::vector<std::uint8_t>& Data() const { return m_Data; }

private:
	const std::vector<std::uint8_t>& m_Data;
	std::vector<Section> m_Sections;
	std::uint64_t m_uiImageBase = 0;
};

/**
*	An engine_weapondata.json signature: the byte pattern ("??" = any byte) and the offsets of its fields in the match. The
*	*Rel32 fields are the last four bytes of their instruction (target = field + 4 + value).
*/
struct HwSignature
{
	std::string name;
	std::vector<int> pattern;	//!< -1 = any byte.
	int iLowNegated = -1;
	int iLastCase = -1;
	int iDefaultRel32 = -1;
	int iImageBaseRel32 = -1;
	int iIndexTable = -1;
	int iJumpTable = -1;
};

bool ParsePattern( const std::string& text, std::vector<int>& pattern )
{
	pattern.clear();

	std::size_t i = 0;

	while( i < text.size() )
	{
		if( text[ i ] == ' ' )
		{
			++i;
			continue;
		}

		if( i + 1 >= text.size() )
			return false;

		if( text[ i ] == '?' && text[ i + 1 ] == '?' )
			pattern.push_back( -1 );
		else
		{
			const auto hex = []( const char c ) -> int
			{
				if( c >= '0' && c <= '9' ) return c - '0';
				if( c >= 'a' && c <= 'f' ) return c - 'a' + 10;
				if( c >= 'A' && c <= 'F' ) return c - 'A' + 10;
				return -1;
			};

			const int iHigh = hex( text[ i ] );
			const int iLow = hex( text[ i + 1 ] );

			if( iHigh < 0 || iLow < 0 )
				return false;

			pattern.push_back( iHigh * 16 + iLow );
		}

		i += 2;
	}

	return !pattern.empty() && pattern[ 0 ] >= 0;
}

/**
*	Whether the code at iRva (after one leading jmp) has a "lea r64, [rip+disp32]" of one of the string RVAs.
*/
bool ReferencesString( const PeImage& image, std::int64_t iRva, const std::vector<std::int64_t>& stringRvas )
{
	const auto& data = image.Data();
	const std::size_t SPAN = 96;

	for( int iStep = 0; iStep < 2; ++iStep )
	{
		const std::int64_t iOffset = image.ToOffset( iRva, SPAN );

		if( iOffset < 0 )
			return false;

		for( std::size_t i = 0; i + 7 <= SPAN; ++i )
		{
			const std::uint8_t* p = &data[ static_cast<std::size_t>( iOffset ) + i ];

			if( ( p[ 0 ] == 0x48 || p[ 0 ] == 0x4C ) && p[ 1 ] == 0x8D && ( p[ 2 ] & 0xC7 ) == 0x05 )
			{
				const std::int64_t iTarget = iRva + static_cast<std::int64_t>( i ) + 7 + image.I32( static_cast<std::size_t>( iOffset ) + i + 3 );

				if( std::find( stringRvas.begin(), stringRvas.end(), iTarget ) != stringRvas.end() )
					return true;
			}
		}

		const std::uint8_t* p = &data[ static_cast<std::size_t>( iOffset ) ];

		if( p[ 0 ] == 0xE9 )
			iRva += 5 + image.I32( static_cast<std::size_t>( iOffset ) + 1 );
		else if( p[ 0 ] == 0xEB )
			iRva += 2 + static_cast<std::int8_t>( p[ 1 ] );
		else
			return false;
	}

	return false;
}

/**
*	The enabled ids of the switch a signature matched at iRva; false if a field does not check out.
*/
bool DecodeSwitch( const PeImage& image, const std::int64_t iRva, const HwSignature& signature, const std::vector<std::int64_t>& stringRvas,
	std::vector<int>& ids )
{
	const auto field = [ & ]( const int iField, std::int32_t& iValue )
	{
		const std::int64_t iOffset = image.ToOffset( iRva + iField, 4 );

		if( iField < 0 || iOffset < 0 )
			return false;

		iValue = image.I32( static_cast<std::size_t>( iOffset ) );
		return true;
	};

	std::int32_t iLowNegated, iLastCase, iDefault, iImageBase, iIndex, iJump;

	if( !field( signature.iLowNegated, iLowNegated ) || !field( signature.iLastCase, iLastCase ) || !field( signature.iDefaultRel32, iDefault )
		|| !field( signature.iImageBaseRel32, iImageBase ) || !field( signature.iIndexTable, iIndex ) || !field( signature.iJumpTable, iJump ) )
	{
		return false;
	}

	//The lea of the image base points at RVA 0.
	if( iRva + signature.iImageBaseRel32 + 4 + iImageBase != 0 )
		return false;

	const std::int64_t iCount = static_cast<std::int64_t>( static_cast<std::uint32_t>( iLastCase ) ) + 1;

	if( iCount <= 0 || iCount > 0x10000 )
		return false;

	const std::int64_t iDefaultRva = iRva + signature.iDefaultRel32 + 4 + iDefault;

	if( !ReferencesString( image, iDefaultRva, stringRvas ) )
		return false;

	const std::int64_t iIndexOffset = image.ToOffset( iIndex, static_cast<std::size_t>( iCount ) );

	if( iIndexOffset < 0 )
		return false;

	const auto& data = image.Data();
	const std::uint8_t* pIndex = &data[ static_cast<std::size_t>( iIndexOffset ) ];
	const std::size_t uiSlots = static_cast<std::size_t>( *std::max_element( pIndex, pIndex + iCount ) ) + 1;
	const std::int64_t iJumpOffset = image.ToOffset( iJump, uiSlots * 4 );

	if( iJumpOffset < 0 )
		return false;

	ids.clear();

	for( std::int64_t i = 0; i < iCount; ++i )
	{
		if( image.U32( static_cast<std::size_t>( iJumpOffset ) + pIndex[ i ] * 4 ) != static_cast<std::uint32_t>( iDefaultRva ) )
			ids.push_back( static_cast<int>( -static_cast<std::int64_t>( iLowNegated ) + i ) );
	}

	return true;
}

/**
*	The GoldSrc build number of an engine dll: the days from Oct 24 1996 to the date of its compile time string
*	("HH:MM:SS Mon DD YYYY", the first one in the file), as Valve's build_number() counts them. -1 if there is none.
*	Ported from build_number() of oxiKKK's goldsrc-buildnumber-extractor (MIT License, Copyright (c) 2025 oxiKKK:
*	licenses/goldsrc-buildnumber-extractor/LICENSE).
*/
int GetGoldSrcBuild( const std::vector<std::uint8_t>& data )
{
	static const char* const MONTHS[ 12 ] = { "Jan", "Feb", "Mar", "Apr", "May", "Jun", "Jul", "Aug", "Sep", "Oct", "Nov", "Dec" };
	static const int MONTH_DAYS[ 12 ] = { 31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31 };

	const auto digit = [ & ]( const std::size_t i ) { return data[ i ] >= '0' && data[ i ] <= '9'; };

	for( std::size_t i = 0; i + 20 <= data.size(); ++i )
	{
		if( data[ i + 2 ] != ':' || data[ i + 5 ] != ':' || data[ i + 8 ] != ' ' || !digit( i ) || !digit( i + 1 ) || !digit( i + 3 )
			|| !digit( i + 4 ) || !digit( i + 6 ) || !digit( i + 7 ) )
		{
			continue;
		}

		int iMonth = 0;

		while( iMonth < 12 && std::memcmp( &data[ i + 9 ], MONTHS[ iMonth ], 3 ) != 0 )
			++iMonth;

		std::size_t j = i + 12;

		if( iMonth == 12 || data[ j ] != ' ' )
			continue;

		while( j < data.size() && data[ j ] == ' ' )
			++j;

		int iDay = 0;

		while( j < data.size() && digit( j ) && iDay < 100 )
			iDay = iDay * 10 + ( data[ j++ ] - '0' );

		if( iDay < 1 || iDay > 31 || j + 5 > data.size() || data[ j ] != ' ' || !digit( j + 1 ) || !digit( j + 2 ) || !digit( j + 3 ) || !digit( j + 4 ) )
			continue;

		const int iYear = ( data[ j + 1 ] - '0' ) * 1000 + ( data[ j + 2 ] - '0' ) * 100 + ( data[ j + 3 ] - '0' ) * 10 + ( data[ j + 4 ] - '0' ) - 1900;

		int iDays = iDay - 1;

		for( int m = 0; m < iMonth; ++m )
			iDays += MONTH_DAYS[ m ];

		iDays += static_cast<int>( ( iYear - 1 ) * 365.25 );

		if( iYear % 4 == 0 && iMonth > 1 )
			++iDays;

		return iDays - 34995;
	}

	return -1;
}

/**
*	Scans hw.dll's .text with the signatures; a signature counts when it matches exactly once.
*/
bool ScanHwWeaponIds( const std::vector<std::uint8_t>& data, const std::string& anchor, const std::vector<HwSignature>& signatures,
	std::vector<int>& ids, std::string& signatureName, std::string& error )
{
	const PeImage image( data );

	if( !image.IsValid() )
	{
		error = "not a PE file";
		return false;
	}

	std::vector<std::int64_t> stringRvas;
	const std::string needle = anchor + '\0';

	for( auto it = data.begin(); ( it = std::search( it, data.end(), needle.begin(), needle.end() ) ) != data.end(); ++it )
	{
		if( const std::int64_t iRva = image.ToRva( static_cast<std::size_t>( it - data.begin() ) ); iRva >= 0 )
			stringRvas.push_back( iRva );
	}

	if( stringRvas.empty() )
	{
		error = "no \"" + anchor + "\" string";
		return false;
	}

	const auto pText = image.Find( ".text" );

	if( !pText )
	{
		error = "no .text section";
		return false;
	}

	const std::uint8_t* const pBegin = &data[ pText->uiRawOffset ];
	const std::size_t uiSize = pText->uiRawSize;

	for( const auto& signature : signatures )
	{
		const std::size_t uiLength = signature.pattern.size();
		const std::uint8_t first = static_cast<std::uint8_t>( signature.pattern[ 0 ] );
		unsigned int uiFound = 0;
		std::vector<int> found;

		for( std::size_t i = 0; i + uiLength <= uiSize; ++i )
		{
			const void* pNext = std::memchr( pBegin + i, first, uiSize - uiLength + 1 - i );

			if( !pNext )
				break;

			i = static_cast<std::size_t>( static_cast<const std::uint8_t*>( pNext ) - pBegin );

			std::size_t j = 1;

			while( j < uiLength && ( signature.pattern[ j ] < 0 || pBegin[ i + j ] == signature.pattern[ j ] ) )
				++j;

			std::vector<int> matchIds;

			if( j == uiLength && DecodeSwitch( image, pText->uiVirtualAddress + static_cast<std::int64_t>( i ), signature, stringRvas, matchIds ) )
			{
				++uiFound;
				found = std::move( matchIds );
			}
		}

		if( uiFound == 1 )
		{
			ids = std::move( found );
			signatureName = signature.name;
			return true;
		}
	}

	error = "no signature matched once";
	return false;
}

/**
*	The engine_handtextures.json "layout": the size of a record and the byte offsets of its fields (8-byte pointers to the
*	file and texture names, 4-byte ints for the rest).
*/
struct HandRecordLayout
{
	int iRecordSize = -1;
	int iFile = -1;
	int iTexture = -1;
	int iMatchHeight = -1;
	int iWidth = -1;
	int iHeight = -1;
	int iOffsetX = -1;
	int iOffsetY = -1;

	bool IsValid() const
	{
		const auto pointer = [ this ]( const int iField ) { return iField >= 0 && iField + 8 <= iRecordSize; };
		const auto integer = [ this ]( const int iField ) { return iField >= 0 && iField + 4 <= iRecordSize; };

		return iRecordSize > 0 && pointer( iFile ) && pointer( iTexture ) && integer( iMatchHeight ) && integer( iWidth )
			&& integer( iHeight ) && integer( iOffsetX ) && integer( iOffsetY );
	}
};

/**
*	The printable, NUL terminated string a pointer (virtual address) of the image points at, at most 128 characters.
*/
bool ReadImageString( const PeImage& image, const std::uint64_t uiAddress, std::string& text )
{
	if( uiAddress <= image.ImageBase() || uiAddress - image.ImageBase() > 0x7FFFFFFFu )
		return false;

	const std::int64_t iOffset = image.ToOffset( static_cast<std::int64_t>( uiAddress - image.ImageBase() ), 1 );

	if( iOffset < 0 )
		return false;

	const auto& data = image.Data();
	text.clear();

	for( std::size_t i = static_cast<std::size_t>( iOffset ); i < data.size() && text.size() <= 128; ++i )
	{
		if( data[ i ] == 0 )
			return !text.empty();

		if( data[ i ] < 0x20 || data[ i ] > 0x7E )
			return false;

		text.push_back( static_cast<char>( data[ i ] ) );
	}

	return false;
}

/**
*	The hand texture record at an RVA, if it looks like one: a "*.tga" file name, a texture name and sizes in range.
*/
bool ReadHandRecord( const PeImage& image, const std::int64_t iRva, const HandRecordLayout& layout, HandTextureType& type )
{
	const std::int64_t iOffset = image.ToOffset( iRva, static_cast<std::size_t>( layout.iRecordSize ) );

	if( iRva < 0 || iOffset < 0 )
		return false;

	const auto pointer = [ & ]( const int iField )
	{
		std::uint64_t uiValue;
		std::memcpy( &uiValue, &image.Data()[ static_cast<std::size_t>( iOffset + iField ) ], 8 );
		return uiValue;
	};

	const auto integer = [ & ]( const int iField ) { return image.I32( static_cast<std::size_t>( iOffset + iField ) ); };

	HandTextureType record;

	if( !ReadImageString( image, pointer( layout.iFile ), record.file ) || !ReadImageString( image, pointer( layout.iTexture ), record.texture ) )
		return false;

	if( record.file.size() <= 4 || ToLower( record.file.substr( record.file.size() - 4 ) ) != ".tga" )
		return false;

	record.type = record.file.substr( 0, record.file.size() - 4 );
	record.iMatchHeight = integer( layout.iMatchHeight );
	record.iWidth = integer( layout.iWidth );
	record.iHeight = integer( layout.iHeight );
	record.iOffsetX = integer( layout.iOffsetX );
	record.iOffsetY = integer( layout.iOffsetY );

	const auto size = []( const int iValue ) { return iValue > 0 && iValue <= 16384; };
	const auto offset = []( const int iValue ) { return iValue >= -4096 && iValue <= 4096; };

	if( !size( record.iMatchHeight ) || !size( record.iWidth ) || !size( record.iHeight ) || !offset( record.iOffsetX ) || !offset( record.iOffsetY ) )
		return false;

	type = std::move( record );
	return true;
}

/**
*	Finds hw.dll's hand texture table: the one record whose file name pointer points at the anchor string ("MaleLong.tga"),
*	then the records before and after it while they look like records (at most 64).
*/
bool ScanHwHandTextures( const std::vector<std::uint8_t>& data, const std::string& anchor, const HandRecordLayout& layout,
	std::vector<HandTextureType>& types, std::int64_t& iTableRva, std::string& error )
{
	const PeImage image( data );

	if( !image.IsValid() || image.ImageBase() == 0 )
	{
		error = "not a PE file";
		return false;
	}

	std::vector<std::int64_t> records;
	const std::string needle = anchor + '\0';

	for( auto it = data.begin(); ( it = std::search( it, data.end(), needle.begin(), needle.end() ) ) != data.end(); ++it )
	{
		if( it != data.begin() && *( it - 1 ) != 0 )
			continue;

		const std::int64_t iStringRva = image.ToRva( static_cast<std::size_t>( it - data.begin() ) );

		if( iStringRva < 0 )
			continue;

		const std::uint64_t uiAddress = image.ImageBase() + static_cast<std::uint64_t>( iStringRva );
		std::uint8_t pointer[ 8 ];
		std::memcpy( pointer, &uiAddress, 8 );

		for( auto ref = data.begin(); ( ref = std::search( ref, data.end(), pointer, pointer + 8 ) ) != data.end(); ++ref )
		{
			const std::int64_t iRva = image.ToRva( static_cast<std::size_t>( ref - data.begin() ) ) - layout.iFile;
			HandTextureType type;

			if( iRva >= 0 && ( iRva + layout.iFile ) % 8 == 0 && ReadHandRecord( image, iRva, layout, type )
				&& std::find( records.begin(), records.end(), iRva ) == records.end() )
			{
				records.push_back( iRva );
			}
		}
	}

	if( records.size() != 1 )
	{
		error = records.empty() ? "no record names \"" + anchor + "\"" : std::to_string( records.size() ) + " records name \"" + anchor + "\"";
		return false;
	}

	const int MAX_RECORDS = 64;
	HandTextureType type;
	std::int64_t iFirst = records.front();

	for( int i = 0; i < MAX_RECORDS && ReadHandRecord( image, iFirst - layout.iRecordSize, layout, type ); ++i )
		iFirst -= layout.iRecordSize;

	types.clear();

	for( std::int64_t iRva = iFirst; static_cast<int>( types.size() ) < MAX_RECORDS && ReadHandRecord( image, iRva, layout, type ); iRva += layout.iRecordSize )
		types.push_back( type );

	iTableRva = iFirst;
	return true;
}
}

bool WeaponIdFilter::IsEnabled( const int iInGameId ) const
{
	if( !bActive )
		return true;

	for( const auto& range : ranges )
	{
		if( iInGameId >= range.first && iInGameId <= range.second )
			return true;
	}

	return false;
}

WeaponIdFilter LoadWeaponIdFilter( const std::string& jsonFileName, const std::string& hwDllFileName )
{
	WeaponIdFilter filter;
	filter.source = "none (no usable " + jsonFileName + "): every weapon record is kept";

	std::vector<std::uint8_t> bytes;

	if( !ReadWholeFile( jsonFileName, bytes ) )
		return filter;

	util::JsonValue root;

	if( !util::JsonValue::Parse( std::string( bytes.begin(), bytes.end() ), root ) || !root.IsObject() )
	{
		filter.warning = "'" + jsonFileName + "': not valid json, every weapon record is kept";
		return filter;
	}

	const auto& metadata = root.Get( "metadata" );

	if( metadata.GetInt( "version", 0 ) != 1 || metadata.GetString( "type" ) != "hw" )
	{
		filter.warning = "'" + jsonFileName + "': metadata version 1, type \"hw\" expected, the file is not used";
		return filter;
	}

	std::vector<HwSignature> signatures;

	if( root.Get( "signatures" ).IsArray() )
	{
		for( const auto& entry : root.Get( "signatures" ).AsArray() )
		{
			HwSignature signature;
			signature.name = entry.GetString( "name" );
			signature.iLowNegated = entry.GetInt( "lowNegated", -1 );
			signature.iLastCase = entry.GetInt( "lastCase", -1 );
			signature.iDefaultRel32 = entry.GetInt( "defaultRel32", -1 );
			signature.iImageBaseRel32 = entry.GetInt( "imageBaseRel32", -1 );
			signature.iIndexTable = entry.GetInt( "indexTable", -1 );
			signature.iJumpTable = entry.GetInt( "jumpTable", -1 );

			if( !ParsePattern( entry.GetString( "pattern" ), signature.pattern ) )
			{
				filter.warning += "'" + jsonFileName + "': signature \"" + signature.name + "\" has a bad pattern, skipped. ";
				continue;
			}

			signatures.push_back( std::move( signature ) );
		}
	}

	std::string scanError = "no hw.dll";
	std::vector<std::uint8_t> hwBytes;

	if( !hwDllFileName.empty() && !signatures.empty() && ReadWholeFile( hwDllFileName, hwBytes ) )
	{
		std::vector<int> ids;
		std::string signatureName;

		if( ScanHwWeaponIds( hwBytes, root.GetString( "anchorString", "Not Enabled %s." ), signatures, ids, signatureName, scanError ) )
		{
			for( const int iId : ids )
			{
				if( !filter.ranges.empty() && filter.ranges.back().second + 1 == iId )
					filter.ranges.back().second = iId;
				else
					filter.ranges.emplace_back( iId, iId );
			}

			filter.bActive = true;
			const int iBuild = GetGoldSrcBuild( hwBytes );
			filter.source = "scanned from " + hwDllFileName + " (" + ( iBuild >= 0 ? "build " + std::to_string( iBuild ) + ", " : std::string() )
				+ "signature \"" + signatureName + "\", " + std::to_string( ids.size() ) + " ids)";
			return filter;
		}
	}
	else if( signatures.empty() )
		scanError = "no signatures";

	const auto& fallback = root.Get( "fallback" );

	if( fallback.Get( "ranges" ).IsArray() )
	{
		for( const auto& range : fallback.Get( "ranges" ).AsArray() )
		{
			if( range.IsArray() && range.AsArray().size() == 2 )
				filter.ranges.emplace_back( range.AsArray()[ 0 ].AsInt(), range.AsArray()[ 1 ].AsInt() );
		}
	}

	if( filter.ranges.empty() )
	{
		filter.warning += "'" + jsonFileName + "': hw.dll scan failed (" + scanError + ") and no fallback ranges, every weapon record is kept";
		return filter;
	}

	filter.bActive = true;
	filter.source = "fallback ranges of " + fallback.GetString( "build", "unknown build" ) + " (hw.dll scan: " + scanError + ")";

	if( !hwDllFileName.empty() )
	{
		const int iBuild = hwBytes.empty() ? -1 : GetGoldSrcBuild( hwBytes );
		filter.warning += "hw.dll" + ( iBuild >= 0 ? " build " + std::to_string( iBuild ) : std::string() ) + " scan failed (" + scanError
			+ "), the weapon ids are the fallback ranges of " + fallback.GetString( "build", "unknown build" );
	}

	return filter;
}

HandTextureTable LoadHandTextureTable( const std::string& jsonFileName, const std::string& hwDllFileName )
{
	HandTextureTable table;
	table.source = "none (no usable " + jsonFileName + ")";

	std::vector<std::uint8_t> bytes;

	if( !ReadWholeFile( jsonFileName, bytes ) )
	{
		table.warning = "'" + jsonFileName + "' not found: no hand texture records, character hands are not drawn";
		return table;
	}

	util::JsonValue root;

	if( !util::JsonValue::Parse( std::string( bytes.begin(), bytes.end() ), root ) || !root.IsObject() )
	{
		table.warning = "'" + jsonFileName + "': not valid json, character hands are not drawn";
		return table;
	}

	const auto& metadata = root.Get( "metadata" );

	if( metadata.GetInt( "version", 0 ) != 1 || metadata.GetString( "type" ) != "hw" )
	{
		table.warning = "'" + jsonFileName + "': metadata version 1, type \"hw\" expected, the file is not used";
		return table;
	}

	HandRecordLayout layout;
	const auto& layoutJson = root.Get( "layout" );
	layout.iRecordSize = layoutJson.GetInt( "recordSize", -1 );
	layout.iFile = layoutJson.GetInt( "file", -1 );
	layout.iTexture = layoutJson.GetInt( "texture", -1 );
	layout.iMatchHeight = layoutJson.GetInt( "matchHeight", -1 );
	layout.iWidth = layoutJson.GetInt( "width", -1 );
	layout.iHeight = layoutJson.GetInt( "height", -1 );
	layout.iOffsetX = layoutJson.GetInt( "offsetX", -1 );
	layout.iOffsetY = layoutJson.GetInt( "offsetY", -1 );

	const std::string anchor = root.GetString( "anchorString" );

	std::string scanError = "no hw.dll";
	std::vector<std::uint8_t> hwBytes;

	if( !layout.IsValid() || anchor.empty() )
		scanError = "no valid layout / anchorString";
	else if( !hwDllFileName.empty() && ReadWholeFile( hwDllFileName, hwBytes ) )
	{
		std::int64_t iTableRva = -1;

		if( ScanHwHandTextures( hwBytes, anchor, layout, table.types, iTableRva, scanError ) )
		{
			char szRva[ 32 ];
			std::snprintf( szRva, sizeof( szRva ), "0x%llX", static_cast<unsigned long long>( iTableRva ) );

			const int iBuild = GetGoldSrcBuild( hwBytes );
			table.source = "scanned from " + hwDllFileName + " (" + ( iBuild >= 0 ? "build " + std::to_string( iBuild ) + ", " : std::string() )
				+ "table at RVA " + szRva + ", " + std::to_string( table.types.size() ) + " records)";
			return table;
		}
	}

	const auto& fallback = root.Get( "fallback" );

	if( fallback.Get( "handTextures" ).IsArray() )
	{
		for( const auto& item : fallback.Get( "handTextures" ).AsArray() )
		{
			if( !item.IsObject() )
				continue;

			HandTextureType type;
			type.file = item.GetString( "file" );
			type.texture = item.GetString( "texture" );
			type.iMatchHeight = item.GetInt( "matchHeight", 0 );
			type.iWidth = item.GetInt( "width", 0 );
			type.iHeight = item.GetInt( "height", 0 );

			if( item.Get( "offset" ).IsArray() && item.Get( "offset" ).AsArray().size() == 2 )
			{
				type.iOffsetX = item.Get( "offset" ).AsArray()[ 0 ].AsInt();
				type.iOffsetY = item.Get( "offset" ).AsArray()[ 1 ].AsInt();
			}

			const auto dot = type.file.find_last_of( '.' );
			type.type = type.file.substr( 0, dot );

			if( !type.type.empty() && !type.texture.empty() )
				table.types.push_back( std::move( type ) );
		}
	}

	if( table.types.empty() )
	{
		table.warning = "'" + jsonFileName + "': hw.dll scan failed (" + scanError + ") and no fallback records, character hands are not drawn";
		return table;
	}

	table.source = "fallback records of " + fallback.GetString( "build", "unknown build" ) + " (hw.dll scan: " + scanError + ")";

	if( !hwDllFileName.empty() )
	{
		const int iBuild = hwBytes.empty() ? -1 : GetGoldSrcBuild( hwBytes );
		table.warning = "hw.dll" + ( iBuild >= 0 ? " build " + std::to_string( iBuild ) : std::string() ) + " hand texture scan failed (" + scanError
			+ "), the records are the fallback of " + fallback.GetString( "build", "unknown build" );
	}

	return table;
}

bool LoadWeaponDataTable( const csoarc::GameArchives& archives, const WeaponIdFilter& filter, WeaponDataTable& table )
{
	table = {};
	table.idFilter = filter.source;

	//hw.dll lists "weapons" / "*.json" through the file system (lstrike/common/weapons/ in the KR packages).
	std::set<std::string> names;

	archives.ForEachEntry( [ & ]( const csoarc::FoundFile& file )
	{
		const std::string name = ToLower( archives.RelativeName( file.archivePath ) );

		if( name.size() > 13 && name.compare( 0, 8, "weapons/" ) == 0 && name.find( '/', 8 ) == std::string::npos
			&& name.compare( name.size() - 5, 5, ".json" ) == 0 )
		{
			names.insert( name );
		}
	} );

	static const char* const MODEL_FORMATS[ WEAPON_MODEL_COUNT ] =
	{
		"models/v_", "models/p_", "models/w_", "models/shop/s_weapon/s_"
	};

	static const char* const MODEL_KEYS[ WEAPON_MODEL_COUNT ] =
	{
		"vModelName", "pModelName", "wModelName", "sModelName"
	};

	unsigned int uiSkipped = 0;

	for( const auto& name : names )
	{
		std::vector<std::uint8_t> data;

		if( !ReadGameFile( archives, name, data ) )
			continue;

		//jsoncons with default_json_parsing: comments and trailing commas are accepted (util::JsonValue does the same).
		std::string text( data.begin(), data.end() );

		if( text.size() >= 3 && static_cast<unsigned char>( text[ 0 ] ) == 0xEF && static_cast<unsigned char>( text[ 1 ] ) == 0xBB
			&& static_cast<unsigned char>( text[ 2 ] ) == 0xBF )
		{
			text.erase( 0, 3 );
		}

		util::JsonValue root;

		if( !util::JsonValue::Parse( text, root ) || !root.IsObject() )
		{
			++uiSkipped;
			continue;
		}

		//Combo guide files only feed the combo manager.
		if( root.HasKey( "combo_data" ) && root.GetBool( "comboGuideOnly", false ) )
			continue;

		//"ingameID", "resourceName" and "wpnClassName" are read without a check: hw.dll throws without them.
		if( !root.HasKey( "ingameID" ) || !root.HasKey( "resourceName" ) || !root.HasKey( "wpnClassName" ) )
		{
			++uiSkipped;
			continue;
		}

		WeaponData weapon;
		weapon.file = name;
		weapon.iInGameId = root.GetInt( "ingameID" );
		weapon.resourceName = root.GetString( "resourceName" );

		if( !filter.IsEnabled( weapon.iInGameId ) )
		{
			++uiSkipped;
			continue;
		}

		if( root.HasKey( "baseWpnName" ) )
		{
			weapon.baseName = root.GetString( "baseWpnName" );

			for( int i = 0; i < WEAPON_MODEL_COUNT; ++i )
				weapon.baseModels[ i ] = std::string( MODEL_FORMATS[ i ] ) + weapon.baseName + ".mdl";
		}

		//sub_180B29730: every slot from "modelName" (else "resourceName"), then each "<slot>ModelName" replaces its slot.
		const std::string modelName = root.HasKey( "modelName" ) ? root.GetString( "modelName" ) : weapon.resourceName;

		for( int i = 0; i < WEAPON_MODEL_COUNT; ++i )
		{
			weapon.models[ i ] = std::string( MODEL_FORMATS[ i ] )
				+ ( root.HasKey( MODEL_KEYS[ i ] ) ? root.GetString( MODEL_KEYS[ i ] ) : modelName ) + ".mdl";
		}

		weapon.bHasTexPrefix = root.HasKey( "texPrefix" );
		weapon.texPrefix = root.GetString( "texPrefix" );
		weapon.bHasVModelTexPrefix = root.HasKey( "vModelTexPrefix" );
		weapon.vModelTexPrefix = root.GetString( "vModelTexPrefix" );
		weapon.iDrawSeq = root.GetInt( "drawSeq" );
		weapon.pAnimSeq = root.GetString( "pAnimSeq" );
		weapon.spriteName = root.GetString( "spriteName" );

		table.weapons.push_back( std::move( weapon ) );
	}

	//The records are sorted before the indices are built (sub_180B17AC0; by InGameID is assumed, the key is not traced).
	std::stable_sort( table.weapons.begin(), table.weapons.end(), []( const WeaponData& lhs, const WeaponData& rhs )
	{
		return lhs.iInGameId < rhs.iInGameId;
	} );

	//sub_180550D40: the skin models of the records with a texPrefix (and base models: hw.dll reads them unchecked).
	for( const auto& weapon : table.weapons )
	{
		if( !weapon.bHasTexPrefix || weapon.baseName.empty() )
			continue;

		for( int i = 0; i < WEAPON_MODEL_COUNT; ++i )
		{
			std::string prefix = weapon.texPrefix;

			if( i == WEAPON_MODEL_V && weapon.bHasVModelTexPrefix )
			{
				//Present and empty: the view model is a model of its own.
				if( weapon.vModelTexPrefix.empty() )
					continue;

				prefix = weapon.vModelTexPrefix;
			}

			table.skinModels.push_back( WeaponSkinModel{ weapon.models[ i ], weapon.baseModels[ i ], std::move( prefix ), weapon.iInGameId, weapon.file } );
		}
	}

	if( table.weapons.empty() )
		return false;

	table.file = "game files: weapons/*.json (" + std::to_string( table.weapons.size() ) + " weapons, "
		+ std::to_string( uiSkipped ) + " skipped)";

	return true;
}
}
