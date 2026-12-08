#include <algorithm>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <sstream>

#include "shared/Logging.h"

#include "filesystem/CGameArchives.h"

#include "StudioEnvMap.h"

namespace studiomdl
{
namespace
{
/**
*	Cube face size used by hw.dll (sub_180BFE0E0 is called with 128).
*/
constexpr int ENV_CUBE_SIZE = 128;

/**
*	Values of the retail game files (shader/@NNN.txt and shader/env.txt in dstrike/estrike/lstrike), used when the
*	files are not next to the model. Token id == env index in all of them.
*/
struct EnvMapFallback
{
	int id;
	const char* cubeName;
	float mulBright;
};

constexpr EnvMapFallback ENV_FALLBACK[] =
{
	{ 0, "env0", 1.0f },
	{ 1, "office", 1.0f },
	{ 2, "cx2", 1.5f },
	{ 3, "cx3", 1.5f },
	{ 4, "wm", 0.5f },
	{ 5, "blue", 1.0f },
	{ 6, "trophy_", 1.5f },
	{ 7, "red", 1.0f },
	{ 8, "crom", 1.0f },
};

/**
*	Mod directories in the game's search order (FileSystem_Nar: PAK lstrike/common, then NAR fstrike, estrike,
*	dstrike, cstrike, valve), so a file present in several of them resolves to the one the game uses
*	(e.g. gfx/env/blue*.tga differs between dstrike and cstrike; the game uses dstrike's).
*/
const char* const GAME_DIR_PREFIXES[] =
{
	"",
	"lstrike/common/",
	"fstrike/",
	"estrike/",
	"dstrike/",
	"cstrike/",
	"valve/",
};

bool ReadTextFile( const std::string& fileName, std::string& content )
{
	std::ifstream file( fileName, std::ios::in | std::ios::binary );

	if( !file.is_open() )
		return false;

	std::ostringstream ss;
	ss << file.rdbuf();
	content = ss.str();
	return true;
}

/**
*	Destination texel of source texel (row y, column x) for each face, in face order rt, bk, lf, ft, up, dn
*	(jump table of sub_180BFE0E0).
*/
int CubeFaceDestIndex( const int face, const int y, const int x, const int n )
{
	switch( face )
	{
	case 1:	return ( n - 1 - y ) * n + x;				//bk: vertical flip
	case 2:	return ( n - 1 - x ) * n + ( n - 1 - y );	//lf: anti-transpose
	case 3:	return y * n + ( n - 1 - x );				//ft: horizontal flip
	default: return x * n + y;							//rt, up, dn: transpose
	}
}
}

int GetEnvMapTokenId( const char* pszTexName )
{
	if( !pszTexName )
		return -1;

	const char* pszToken = nullptr;

	if( pszTexName[ 0 ] == '@' )
	{
		pszToken = pszTexName;
	}
	else if( pszTexName[ 1 ] && pszTexName[ 2 ] && pszTexName[ 3 ] == '@' )
	{
		pszToken = pszTexName + 3;
	}

	if( !pszToken || !pszToken[ 1 ] || !pszToken[ 2 ] || !pszToken[ 3 ] )
		return -1;

	//"@00a" is treated as "@000".
	if( pszToken[ 1 ] == '0' && pszToken[ 2 ] == '0' && pszToken[ 3 ] == 'a' )
		return 0;

	const int id = 10 * pszToken[ 2 ] + pszToken[ 3 ] - ( 10 * '0' + '0' );

	if( id < 0 || id > 99 )
		return -1;

	return id;
}

int GetEnvMapTokenIdAnywhere( const char* pszName )
{
	if( !pszName )
		return -1;

	const char* const pszAt = std::strchr( pszName, '@' );

	if( !pszAt || std::strlen( pszAt ) <= 4 )
		return -1;

	if( pszAt[ 2 ] < '0' || pszAt[ 2 ] > '9' || pszAt[ 3 ] < '0' || pszAt[ 3 ] > '9' )
		return -1;

	return 10 * ( pszAt[ 2 ] - '0' ) + ( pszAt[ 3 ] - '0' );
}

std::string ResolveLooseFileNearModel( const std::string& modelFilePath, const std::string& relativePath )
{
	if( modelFilePath.empty() || relativePath.empty() )
		return {};

	std::error_code error;

	auto& archives = filesystem::CGameArchives::Instance();

	//A model opened from the game archives (extracted to the archive cache) takes its files from the archives only.
	if( archives.IsMounted() && archives.IsCachePath( modelFilePath ) )
		return {};

	std::filesystem::path dir = std::filesystem::path( modelFilePath ).parent_path();

	for( int depth = 0; depth < 8 && !dir.empty(); ++depth )
	{
		for( const char* pszPrefix : GAME_DIR_PREFIXES )
		{
			const auto candidate = dir / ( std::string( pszPrefix ) + relativePath );

			if( std::filesystem::is_regular_file( candidate, error ) )
			{
				//Loose files inside the install's Data folder do not override the archives (they are looked up last).
				if( archives.IsInDataDir( candidate.u8string() ) )
					continue;

				return candidate.string();
			}
		}

		if( dir == dir.root_path() )
			break;

		dir = dir.parent_path();
	}

	return {};
}

std::string ResolveGameFile( const std::string& modelFilePath, const std::string& relativePath )
{
	if( modelFilePath.empty() || relativePath.empty() )
		return {};

	if( auto file = ResolveLooseFileNearModel( modelFilePath, relativePath ); !file.empty() )
		return file;

	std::error_code error;

	auto& archives = filesystem::CGameArchives::Instance();

	//CSO install: the game's lookup order over its archives, then the loose file under Data.
	if( archives.IsMounted() )
	{
		if( auto file = archives.ResolveGameFile( relativePath ); !file.empty() )
			return std::filesystem::u8path( file ).string();
	}

	//Fallback: the viewer's current directory (shader/ and gfx/env/ shipped next to the viewer, viewer configurations).
	if( const auto currentDir = std::filesystem::current_path( error ); !error )
	{
		for( const char* pszPrefix : GAME_DIR_PREFIXES )
		{
			const auto candidate = currentDir / ( std::string( pszPrefix ) + relativePath );

			if( std::filesystem::is_regular_file( candidate, error ) )
				return candidate.string();
		}
	}

	return {};
}

bool LoadEnvMapMaterial( const std::string& modelFilePath, const int tokenId, EnvMapMaterial& material )
{
	material = {};

	if( tokenId < 0 || tokenId > 99 )
		return false;

	char szName[ 32 ];
	std::snprintf( szName, sizeof( szName ), "shader/@%03d.txt", tokenId );

	std::string content;

	if( const auto materialPath = ResolveGameFile( modelFilePath, szName ); !materialPath.empty() && ReadTextFile( materialPath, content ) )
	{
		std::istringstream stream( content );
		std::string line;

		int type = -1;

		while( std::getline( stream, line ) )
		{
			std::istringstream lineStream( line );

			std::string first;
			if( !( lineStream >> first ) )
				continue;

			if( first == "type" )
			{
				lineStream >> type;
				continue;
			}

			std::string key;
			float value = 0;

			if( !( lineStream >> key >> value ) )
				continue;

			if( key == "env" )
				material.envIndex = static_cast<int>( value );
			else if( key == "mulBright" )
				material.mulBright = value;
			else if( key == "addBright" )
				material.addBright = value;
		}

		if( type != 0 )
		{
			Warning( "Environment map material \"%s\" has type %d, only type 0 is supported\n", materialPath.c_str(), type );
			return false;
		}

		if( const auto envPath = ResolveGameFile( modelFilePath, "shader/env.txt" ); !envPath.empty() && ReadTextFile( envPath, content ) )
		{
			std::istringstream envStream( content );

			while( std::getline( envStream, line ) )
			{
				std::istringstream lineStream( line );

				int index;
				std::string name;

				if( ( lineStream >> index >> name ) && index == material.envIndex )
				{
					material.cubeName = name;
					break;
				}
			}
		}
	}

	if( material.cubeName.empty() )
	{
		const int envIndex = material.envIndex >= 0 ? material.envIndex : tokenId;

		for( const auto& fallback : ENV_FALLBACK )
		{
			if( fallback.id == envIndex )
			{
				//Only take the brightness from the table if the material file was missing too.
				if( material.envIndex < 0 )
					material.mulBright = fallback.mulBright;

				material.envIndex = envIndex;
				material.cubeName = fallback.cubeName;
				break;
			}
		}
	}

	return !material.cubeName.empty();
}

bool LoadTga( const std::string& fileName, TgaImage& image )
{
	image = {};

	std::ifstream file( fileName, std::ios::in | std::ios::binary );

	if( !file.is_open() )
		return false;

	const std::vector<std::uint8_t> data( ( std::istreambuf_iterator<char>( file ) ), std::istreambuf_iterator<char>() );

	if( data.size() < 18 )
		return false;

	const int idLength = data[ 0 ];
	const int colorMapType = data[ 1 ];
	const int imageType = data[ 2 ];
	const int colorMapLength = data[ 5 ] | ( data[ 6 ] << 8 );
	const int colorMapEntryBits = data[ 7 ];
	const int width = data[ 12 ] | ( data[ 13 ] << 8 );
	const int height = data[ 14 ] | ( data[ 15 ] << 8 );
	const int bits = data[ 16 ];
	const int descriptor = data[ 17 ];

	const int colorMapStart = data[ 3 ] | ( data[ 4 ] << 8 );

	const bool bRle = imageType == 9 || imageType == 10 || imageType == 11;
	const bool bGrey = imageType == 3 || imageType == 11;
	//Colour-mapped: 8 bit indices into a palette (most gfx/tattoo hand textures).
	const bool bMapped = imageType == 1 || imageType == 9;

	if( ( imageType != 1 && imageType != 2 && imageType != 3 && imageType != 9 && imageType != 10 && imageType != 11 ) || width <= 0 || height <= 0 )
		return false;

	if( bMapped )
	{
		if( !colorMapType || bits != 8 || colorMapLength <= 0
			|| ( colorMapEntryBits != 15 && colorMapEntryBits != 16 && colorMapEntryBits != 24 && colorMapEntryBits != 32 ) )
			return false;
	}
	else if( bGrey ? bits != 8 : ( bits != 24 && bits != 32 ) )
		return false;

	const size_t pixelSize = static_cast<size_t>( bits / 8 );
	const size_t paletteOffset = 18 + idLength;
	const size_t paletteEntrySize = static_cast<size_t>( ( colorMapEntryBits + 7 ) / 8 );
	size_t offset = paletteOffset + ( colorMapType ? colorMapLength * paletteEntrySize : 0 );

	if( offset > data.size() )
		return false;

	//Palette as RGBA.
	std::vector<std::uint8_t> palette;

	if( bMapped )
	{
		palette.resize( static_cast<size_t>( colorMapLength ) * 4 );

		for( int i = 0; i < colorMapLength; ++i )
		{
			const std::uint8_t* pEntry = &data[ paletteOffset + i * paletteEntrySize ];
			std::uint8_t* pColor = &palette[ static_cast<size_t>( i ) * 4 ];

			if( paletteEntrySize == 2 )
			{
				const int value = pEntry[ 0 ] | ( pEntry[ 1 ] << 8 );
				pColor[ 0 ] = static_cast<std::uint8_t>( ( ( value >> 10 ) & 0x1F ) * 255 / 31 );
				pColor[ 1 ] = static_cast<std::uint8_t>( ( ( value >> 5 ) & 0x1F ) * 255 / 31 );
				pColor[ 2 ] = static_cast<std::uint8_t>( ( value & 0x1F ) * 255 / 31 );
				pColor[ 3 ] = 255;
			}
			else
			{
				pColor[ 0 ] = pEntry[ 2 ];
				pColor[ 1 ] = pEntry[ 1 ];
				pColor[ 2 ] = pEntry[ 0 ];
				pColor[ 3 ] = paletteEntrySize == 4 ? pEntry[ 3 ] : 255;
			}
		}
	}

	const size_t pixelCount = static_cast<size_t>( width ) * height;

	std::vector<std::uint8_t> pixels;
	pixels.reserve( pixelCount * pixelSize );

	if( bRle )
	{
		while( pixels.size() < pixelCount * pixelSize )
		{
			if( offset >= data.size() )
				return false;

			const int header = data[ offset++ ];
			const size_t count = static_cast<size_t>( header & 0x7F ) + 1;

			if( header & 0x80 )
			{
				if( offset + pixelSize > data.size() )
					return false;

				for( size_t i = 0; i < count; ++i )
					pixels.insert( pixels.end(), data.begin() + offset, data.begin() + offset + pixelSize );

				offset += pixelSize;
			}
			else
			{
				if( offset + count * pixelSize > data.size() )
					return false;

				pixels.insert( pixels.end(), data.begin() + offset, data.begin() + offset + count * pixelSize );
				offset += count * pixelSize;
			}
		}

		pixels.resize( pixelCount * pixelSize );
	}
	else
	{
		if( offset + pixelCount * pixelSize > data.size() )
			return false;

		pixels.assign( data.begin() + offset, data.begin() + offset + pixelCount * pixelSize );
	}

	image.width = width;
	image.height = height;
	image.bHasAlpha = bMapped ? colorMapEntryBits == 32 : bits == 32;
	image.rgba.resize( pixelCount * 4 );

	//Bit 5 of the descriptor set = top-left origin, else rows are stored bottom up.
	const bool bTopDown = ( descriptor & 0x20 ) != 0;

	for( int y = 0; y < height; ++y )
	{
		const int sourceRow = bTopDown ? y : height - 1 - y;

		for( int x = 0; x < width; ++x )
		{
			const std::uint8_t* pSource = &pixels[ ( static_cast<size_t>( sourceRow ) * width + x ) * pixelSize ];
			std::uint8_t* pDest = &image.rgba[ ( static_cast<size_t>( y ) * width + x ) * 4 ];

			if( bMapped )
			{
				const int index = pSource[ 0 ] - colorMapStart;

				if( index >= 0 && index < colorMapLength )
					std::copy_n( &palette[ static_cast<size_t>( index ) * 4 ], 4, pDest );
				else
					pDest[ 0 ] = pDest[ 1 ] = pDest[ 2 ] = 0, pDest[ 3 ] = 255;
			}
			else if( bGrey )
			{
				pDest[ 0 ] = pDest[ 1 ] = pDest[ 2 ] = pSource[ 0 ];
				pDest[ 3 ] = 255;
			}
			else
			{
				pDest[ 0 ] = pSource[ 2 ];
				pDest[ 1 ] = pSource[ 1 ];
				pDest[ 2 ] = pSource[ 0 ];
				pDest[ 3 ] = pixelSize == 4 ? pSource[ 3 ] : 255;
			}
		}
	}

	return true;
}

GLuint LoadEnvCubeMap( const std::string& modelFilePath, const std::string& cubeName )
{
	//Face order of the engine and the GL target each one is uploaded to.
	static const char* const FACE_SUFFIXES[ 6 ] = { "rt", "bk", "lf", "ft", "up", "dn" };
	static const GLenum FACE_TARGETS[ 6 ] =
	{
		GL_TEXTURE_CUBE_MAP_POSITIVE_X,
		GL_TEXTURE_CUBE_MAP_POSITIVE_Y,
		GL_TEXTURE_CUBE_MAP_NEGATIVE_X,
		GL_TEXTURE_CUBE_MAP_NEGATIVE_Y,
		GL_TEXTURE_CUBE_MAP_POSITIVE_Z,
		GL_TEXTURE_CUBE_MAP_NEGATIVE_Z
	};

	constexpr int n = ENV_CUBE_SIZE;

	std::vector<std::uint8_t> faces[ 6 ];
	bool bAllAlpha = true;

	for( int face = 0; face < 6; ++face )
	{
		const auto fileName = ResolveGameFile( modelFilePath, "gfx/env/" + cubeName + FACE_SUFFIXES[ face ] + ".tga" );

		TgaImage image;

		if( fileName.empty() || !LoadTga( fileName, image ) )
		{
			Warning( "Environment map \"gfx/env/%s%s.tga\" not found or not a supported TGA\n", cubeName.c_str(), FACE_SUFFIXES[ face ] );
			return 0;
		}

		bAllAlpha = bAllAlpha && image.bHasAlpha;

		auto& dest = faces[ face ];
		dest.resize( static_cast<size_t>( n ) * n * 4 );

		for( int y = 0; y < n; ++y )
		{
			const int sourceY = y * image.height / n;

			for( int x = 0; x < n; ++x )
			{
				const int sourceX = x * image.width / n;

				std::memcpy(
					&dest[ static_cast<size_t>( CubeFaceDestIndex( face, y, x, n ) ) * 4 ],
					&image.rgba[ ( static_cast<size_t>( sourceY ) * image.width + sourceX ) * 4 ],
					4 );
			}
		}
	}

	GLuint texture = 0;
	glGenTextures( 1, &texture );

	glBindTexture( GL_TEXTURE_CUBE_MAP, texture );

	//All faces need the same internal format; the engine picks RGBA8 for 32 bit TGAs and RGB8 otherwise.
	const GLint internalFormat = bAllAlpha ? GL_RGBA8 : GL_RGB8;

	for( int face = 0; face < 6; ++face )
	{
		glTexImage2D( FACE_TARGETS[ face ], 0, internalFormat, n, n, 0, GL_RGBA, GL_UNSIGNED_BYTE, faces[ face ].data() );
	}

	glTexParameteri( GL_TEXTURE_CUBE_MAP, GL_TEXTURE_MIN_FILTER, GL_LINEAR );
	glTexParameteri( GL_TEXTURE_CUBE_MAP, GL_TEXTURE_MAG_FILTER, GL_LINEAR );
	glTexParameteri( GL_TEXTURE_CUBE_MAP, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE );
	glTexParameteri( GL_TEXTURE_CUBE_MAP, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE );
	glTexParameteri( GL_TEXTURE_CUBE_MAP, GL_TEXTURE_WRAP_R, GL_CLAMP_TO_EDGE );

	glBindTexture( GL_TEXTURE_CUBE_MAP, 0 );

	return texture;
}
}
