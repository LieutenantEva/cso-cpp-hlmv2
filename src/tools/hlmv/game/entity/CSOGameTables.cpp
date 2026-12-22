#include <algorithm>
#include <cctype>
#include <cstring>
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

const std::vector<HandTextureType>& GetHandTextureTypes()
{
	static const std::vector<HandTextureType> TYPES =
	{
		{ "MaleLong", "MaleLong.tga", "cso_highq_hand__long_512.bmp", 502, 512, 512, 3, 4 },
		{ "MaleShort", "MaleShort.tga", "cso_highq_hand_512.bmp", 505, 512, 512, 2, 1 },
		{ "FemaleLong", "FemaleLong.tga", "cso_girl_hand_long.bmp", 505, 512, 512, 4, 3 },
		{ "FemaleShort", "FemaleShort.tga", "cso_girl_hand.bmp", 506, 512, 512, 2, 1 },
		{ "MaleOrg", "MaleOrg.tga", "hand.bmp", 252, 256, 256, 0, 2 },
	};

	return TYPES;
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

bool LoadCharacterHandsTable( const csoarc::GameArchives& archives, CharacterHandsTable& table )
{
	table = {};

	//tattoo.cso (TEA), or the plain tattoo.csv where it is missing; ReadGameFile decrypts.
	std::vector<std::uint8_t> data;
	std::string tattooFile;

	if( !ReadGameFile( archives, "gfx/tattoo/tattoo.cso", data, &tattooFile ) )
		return false;

	const auto tattooRows = ParseCsv( DecodeGameText( data.data(), data.size() ) );

	//Which gfx/tattoo/<resource>_<type>.tga/.dds exist.
	const auto& types = GetHandTextureTypes();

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

bool IsWeaponDataEnabled( const int iInGameId )
{
	//The case labels of the loader's switch on "ingameID" (x64 KR hw.dll build 11002: sub_180B5A880); the default
	//logs "Not Enabled %s." and drops the record.
	static const int RANGES[][ 2 ] =
	{
		{ 486, 486 }, { 492, 492 }, { 494, 494 }, { 496, 499 }, { 502, 507 }, { 509, 514 }, { 521, 554 }, { 556, 753 },
		{ 755, 757 }, { 759, 760 }
	};

	for( const auto& range : RANGES )
	{
		if( iInGameId >= range[ 0 ] && iInGameId <= range[ 1 ] )
			return true;
	}

	return false;
}

bool LoadWeaponDataTable( const csoarc::GameArchives& archives, WeaponDataTable& table )
{
	table = {};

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

		if( !IsWeaponDataEnabled( weapon.iInGameId ) )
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
