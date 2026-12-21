#include <algorithm>
#include <cassert>
#include <cstdio>
#include <cstring>
#include <memory>
#include <string>
#include <vector>

#include "shared/Const.h"
#include "shared/studiomodel/DDS.h"

#include "utility/ByteSwap.h"
#include "utility/IOUtils.h"

#include "graphics/Palette.h"

#include "CSprite.h"

namespace sprite
{
namespace
{
/**
*	Converts an 8 bit indexed palette into a 32 bit palette using the given format.
*	@param pInPalette 8 bit indexed palette.
*	@param pRGBAPalette 32 bit RGBA palette.
*	@param format Texture format to convert to.
*/
void Convert8To32Bit( const byte* pInPalette, byte* pRGBAPalette, const TexFormat::TexFormat format )
{
	assert( pInPalette );
	assert( pRGBAPalette );

	byte* pRGBA = pRGBAPalette;

	switch( format )
	{
	default: //TODO: warn
	case TexFormat::SPR_NORMAL:
	case TexFormat::SPR_ADDITIVE:
		{
			for( size_t uiIndex = 0; uiIndex < PALETTE_ENTRIES; ++uiIndex, pRGBA += 4 )
			{
				pRGBA[ 0 ] = pInPalette[ uiIndex * 3 ];
				pRGBA[ 1 ] = pInPalette[ uiIndex * 3 + 1 ];
				pRGBA[ 2 ] = pInPalette[ uiIndex * 3 + 2 ];
				pRGBA[ 3 ] = 0xFF;
			}

			break;
		}

	case TexFormat::SPR_INDEXALPHA:
		{
			for( size_t uiIndex = 0; uiIndex < PALETTE_ENTRIES; ++uiIndex, pRGBA += 4 )
			{
				pRGBA[ 0 ] = pInPalette[ uiIndex * 3 ];
				pRGBA[ 1 ] = pInPalette[ uiIndex * 3 + 1 ];
				pRGBA[ 2 ] = pInPalette[ uiIndex * 3 + 2 ];
				pRGBA[ 3 ] = static_cast<byte>( uiIndex );
			}

			break;
		}

	case TexFormat::SPR_ALPHTEST:
		{
			for( size_t uiIndex = 0; uiIndex < PALETTE_ENTRIES; ++uiIndex, pRGBA += 4 )
			{
				pRGBA[ 0 ] = pInPalette[ uiIndex * 3 ];
				pRGBA[ 1 ] = pInPalette[ uiIndex * 3 + 1 ];
				pRGBA[ 2 ] = pInPalette[ uiIndex * 3 + 2 ];
				pRGBA[ 3 ] = pInPalette[ uiIndex ] == 255 ? pInPalette[ uiIndex ] : 0xFF;
			}

			//Zero out the transparent color.
			memset( pRGBAPalette + 255 * 4, 0, sizeof( byte ) * 4 );

			break;
		}
	}
}

byte* LoadSpriteFrame( byte* pIn, mspriteframe_t** ppFrame, const int iFrame, const byte* pRGBAPalette )
{
	assert( pIn );
	assert( ppFrame );

	dspriteframe_t* pFrame = reinterpret_cast<dspriteframe_t*>( pIn );

	const int iWidth = LittleValue( pFrame->width );
	const int iHeight = LittleValue( pFrame->height );

	const glm::ivec2 vecOrigin{ LittleValue( pFrame->origin[ 0 ] ), LittleValue( pFrame->origin[ 1 ] ) };

	mspriteframe_t* pSpriteFrame = new mspriteframe_t;

	memset( pSpriteFrame, 0, sizeof( mspriteframe_t ) );

	*ppFrame = pSpriteFrame;

	pSpriteFrame->width		= LittleValue( pFrame->width );
	pSpriteFrame->height	= LittleValue( pFrame->height );

	pSpriteFrame->up		= static_cast<float>( vecOrigin[ 1 ] );
	pSpriteFrame->down		= static_cast<float>( vecOrigin[ 1 ] - iHeight );
	pSpriteFrame->left		= static_cast<float>( vecOrigin[ 0 ] );
	pSpriteFrame->right		= static_cast<float>( iWidth + vecOrigin[ 0 ] );

	byte* pPixelData = reinterpret_cast<byte*>( pFrame + 1 );

	glGenTextures( 1, &pSpriteFrame->gl_texturenum );

	std::unique_ptr<byte[]> rgba = std::make_unique<byte[]>( iWidth * iHeight * 4 );

	byte* out  = rgba.get();

	//Row by row: the pixels are stored width * height, rows of iWidth. (The old loop ran rows over the width, which only
	//worked for square frames: a 128x96 frame such as rifle_smoke came out as horizontal streaks, read past its data.)
	for( int iRow = 0; iRow < iHeight; ++iRow )
	{
		for( int iCol = 0; iCol < iWidth; ++iCol, out += 4 )
		{
			const byte* const pColor = &pRGBAPalette[ pPixelData[ iRow * iWidth + iCol ] * 4 ];
			out[ 0 ] = pColor[ 0 ];
			out[ 1 ] = pColor[ 1 ];
			out[ 2 ] = pColor[ 2 ];
			out[ 3 ] = pColor[ 3 ];
		}
	}

	//TODO: this is the same code as used by studiomodel. Refactor.
	//TODO: it might be better to upload sprites as a single large texture containing all frames.
	glBindTexture( GL_TEXTURE_2D, pSpriteFrame->gl_texturenum );
	glTexImage2D( GL_TEXTURE_2D, 0, GL_RGBA, iWidth, iHeight, 0, GL_RGBA, GL_UNSIGNED_BYTE, rgba.get() );
	glTexEnvf( GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_MODULATE );
	glTexParameteri( GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR );
	glTexParameteri( GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR );

	return pPixelData + ( iWidth * iHeight );
}

byte* LoadSpriteGroup( byte* pIn, mspriteframe_t** ppFrame, const int iFrame, const byte* pRGBAPalette )
{
	dspritegroup_t* pGroup = reinterpret_cast<dspritegroup_t*>( pIn );

	const int iNumFrames = LittleValue( pGroup->numframes );

	const size_t size = sizeof( mspritegroup_t ) + ( ( iNumFrames - 1 ) * sizeof( mspriteframe_t* ) );

	mspritegroup_t* pSpriteGroup = reinterpret_cast<mspritegroup_t*>( new byte[ size ] );

	memset( pSpriteGroup, 0, size );

	*ppFrame = reinterpret_cast<mspriteframe_t*>( pSpriteGroup );

	pSpriteGroup->numframes = iNumFrames;

	float* pInIntervals = reinterpret_cast<float*>( pGroup + 1 );

	float* pOutIntervals = pSpriteGroup->intervals = new float[ iNumFrames ];

	for( int iIndex = 0; iIndex < iNumFrames; ++iIndex, ++pInIntervals, ++pOutIntervals )
	{
		*pOutIntervals = LittleValue( *pInIntervals );

		//TODO: error checking
	}

	byte* pInput = reinterpret_cast<byte*>( pInIntervals );

	for( int iIndex = 0; iIndex < iNumFrames; ++iIndex )
	{
		pInput = LoadSpriteFrame( pInput, &pSpriteGroup->frames[ iIndex ], iFrame * 100 + iIndex, pRGBAPalette );
	}

	return pInput;
}

uint32_t ReadU32LE( const byte* pData, size_t offset )
{
	return static_cast<uint32_t>( pData[ offset ] ) |
		( static_cast<uint32_t>( pData[ offset + 1 ] ) << 8 ) |
		( static_cast<uint32_t>( pData[ offset + 2 ] ) << 16 ) |
		( static_cast<uint32_t>( pData[ offset + 3 ] ) << 24 );
}

uint16_t ReadU16LE( const byte* pData, size_t offset )
{
	return static_cast<uint16_t>( pData[ offset ] ) |
		( static_cast<uint16_t>( pData[ offset + 1 ] ) << 8 );
}

void DecodeRGB565( uint16_t c, byte& r, byte& g, byte& b )
{
	const uint8_t r5 = ( c >> 11 ) & 0x1F;
	const uint8_t g6 = ( c >> 5 ) & 0x3F;
	const uint8_t b5 = c & 0x1F;
	r = static_cast<byte>( ( r5 << 3 ) | ( r5 >> 2 ) );
	g = static_cast<byte>( ( g6 << 2 ) | ( g6 >> 4 ) );
	b = static_cast<byte>( ( b5 << 3 ) | ( b5 >> 2 ) );
}

void DecodeDXT1Block( const byte* src, byte* dst, int stride )
{
	const uint16_t c0 = ReadU16LE( src, 0 );
	const uint16_t c1 = ReadU16LE( src, 2 );
	const uint32_t bits = ReadU32LE( src, 4 );

	byte colors[ 4 ][ 4 ] = {};
	DecodeRGB565( c0, colors[ 0 ][ 0 ], colors[ 0 ][ 1 ], colors[ 0 ][ 2 ] );
	colors[ 0 ][ 3 ] = 255;
	DecodeRGB565( c1, colors[ 1 ][ 0 ], colors[ 1 ][ 1 ], colors[ 1 ][ 2 ] );
	colors[ 1 ][ 3 ] = 255;

	if( c0 > c1 )
	{
		for( int ch = 0; ch < 3; ++ch )
		{
			colors[ 2 ][ ch ] = static_cast<byte>( ( 2 * colors[ 0 ][ ch ] + colors[ 1 ][ ch ] ) / 3 );
			colors[ 3 ][ ch ] = static_cast<byte>( ( colors[ 0 ][ ch ] + 2 * colors[ 1 ][ ch ] ) / 3 );
		}
		colors[ 2 ][ 3 ] = 255;
		colors[ 3 ][ 3 ] = 255;
	}
	else
	{
		for( int ch = 0; ch < 3; ++ch )
		{
			colors[ 2 ][ ch ] = static_cast<byte>( ( colors[ 0 ][ ch ] + colors[ 1 ][ ch ] ) / 2 );
			colors[ 3 ][ ch ] = 0;
		}
		colors[ 2 ][ 3 ] = 255;
		colors[ 3 ][ 3 ] = 0;
	}

	for( int y = 0; y < 4; ++y )
	{
		for( int x = 0; x < 4; ++x )
		{
			const uint32_t idx = ( bits >> ( 2 * ( y * 4 + x ) ) ) & 0x3;
			byte* out = dst + y * stride + x * 4;
			out[ 0 ] = colors[ idx ][ 0 ];
			out[ 1 ] = colors[ idx ][ 1 ];
			out[ 2 ] = colors[ idx ][ 2 ];
			out[ 3 ] = colors[ idx ][ 3 ];
		}
	}
}

void DecodeDXTColorBlock( const byte* src, byte* dst, int stride )
{
	const uint16_t c0 = ReadU16LE( src, 0 );
	const uint16_t c1 = ReadU16LE( src, 2 );
	const uint32_t bits = ReadU32LE( src, 4 );

	byte colors[ 4 ][ 3 ] = {};
	DecodeRGB565( c0, colors[ 0 ][ 0 ], colors[ 0 ][ 1 ], colors[ 0 ][ 2 ] );
	DecodeRGB565( c1, colors[ 1 ][ 0 ], colors[ 1 ][ 1 ], colors[ 1 ][ 2 ] );

	for( int ch = 0; ch < 3; ++ch )
	{
		colors[ 2 ][ ch ] = static_cast<byte>( ( 2 * colors[ 0 ][ ch ] + colors[ 1 ][ ch ] ) / 3 );
		colors[ 3 ][ ch ] = static_cast<byte>( ( colors[ 0 ][ ch ] + 2 * colors[ 1 ][ ch ] ) / 3 );
	}

	for( int y = 0; y < 4; ++y )
	{
		for( int x = 0; x < 4; ++x )
		{
			const uint32_t idx = ( bits >> ( 2 * ( y * 4 + x ) ) ) & 0x3;
			byte* out = dst + y * stride + x * 4;
			out[ 0 ] = colors[ idx ][ 0 ];
			out[ 1 ] = colors[ idx ][ 1 ];
			out[ 2 ] = colors[ idx ][ 2 ];
		}
	}
}

void DecodeDXT3Block( const byte* src, byte* dst, int stride )
{
	DecodeDXTColorBlock( src + 8, dst, stride );

	for( int y = 0; y < 4; ++y )
	{
		const uint16_t rowAlpha = ReadU16LE( src, y * 2 );
		for( int x = 0; x < 4; ++x )
		{
			const uint8_t a4 = ( rowAlpha >> ( 4 * x ) ) & 0xF;
			dst[ y * stride + x * 4 + 3 ] = static_cast<byte>( ( a4 << 4 ) | a4 );
		}
	}
}

void DecodeDXT5Block( const byte* src, byte* dst, int stride )
{
	DecodeDXTColorBlock( src + 8, dst, stride );

	const uint8_t a0 = src[ 0 ];
	const uint8_t a1 = src[ 1 ];
	byte alphas[ 8 ] = { a0, a1 };
	if( a0 > a1 )
	{
		for( int i = 1; i <= 6; ++i )
			alphas[ i + 1 ] = static_cast<byte>( ( ( 7 - i ) * a0 + i * a1 ) / 7 );
	}
	else
	{
		for( int i = 1; i <= 4; ++i )
			alphas[ i + 1 ] = static_cast<byte>( ( ( 5 - i ) * a0 + i * a1 ) / 5 );
		alphas[ 6 ] = 0;
		alphas[ 7 ] = 255;
	}

	uint64_t alphaBits = 0;
	for( int i = 0; i < 6; ++i )
		alphaBits |= static_cast<uint64_t>( src[ 2 + i ] ) << ( 8 * i );

	for( int y = 0; y < 4; ++y )
	{
		for( int x = 0; x < 4; ++x )
		{
			const uint32_t idx = static_cast<uint32_t>( ( alphaBits >> ( 3 * ( y * 4 + x ) ) ) & 0x7 );
			dst[ y * stride + x * 4 + 3 ] = alphas[ idx ];
		}
	}
}

bool DecodeDDSToRGBA( const byte* pDDS, size_t ddsSize, int& outWidth, int& outHeight, std::vector<byte>& outRGBA, size_t& outConsumedBytes )
{
	if( ddsSize < 128 )
		return false;

	constexpr uint32_t DDS_MAGIC = 0x20534444; // 'DDS '
	constexpr uint32_t FOURCC_DXT1 = 0x31545844;
	constexpr uint32_t FOURCC_DXT3 = 0x33545844;
	constexpr uint32_t FOURCC_DXT5 = 0x35545844;
	constexpr uint32_t FOURCC_DX10 = 0x30315844;

	if( ReadU32LE( pDDS, 0 ) != DDS_MAGIC || ReadU32LE( pDDS, 4 ) != 124 )
		return false;

	outHeight = static_cast<int>( ReadU32LE( pDDS, 12 ) );
	outWidth = static_cast<int>( ReadU32LE( pDDS, 16 ) );
	const uint32_t pitchOrLinearSize = ReadU32LE( pDDS, 20 );
	const uint32_t pfFlags = ReadU32LE( pDDS, 80 );
	const uint32_t fourCC = ReadU32LE( pDDS, 84 );

	if( outWidth <= 0 || outHeight <= 0 )
		return false;

	if( ( pfFlags & 0x4 ) && fourCC == FOURCC_DX10 )
	{
		studiomdl::dds::Image image;
		std::string err;
		if( !studiomdl::dds::Parse( pDDS, ddsSize, image, err ) || image.isBC7 )
			return false;
		outWidth = image.width;
		outHeight = image.height;
		outRGBA = std::move( image.data );
		outConsumedBytes = 148 + ( pitchOrLinearSize > 0 ? pitchOrLinearSize : static_cast<size_t>( outWidth ) * outHeight * 4 );
		return true;
	}

	const byte* pPixels = pDDS + 128;
	const size_t blocksX = static_cast<size_t>( ( outWidth + 3 ) / 4 );
	const size_t blocksY = static_cast<size_t>( ( outHeight + 3 ) / 4 );

	if( ( pfFlags & 0x4 ) && ( fourCC == FOURCC_DXT1 || fourCC == FOURCC_DXT3 || fourCC == FOURCC_DXT5 ) )
	{
		const size_t blockBytes = ( fourCC == FOURCC_DXT1 ) ? 8 : 16;
		const size_t minDataSize = blocksX * blocksY * blockBytes;
		const size_t frameDataSize = pitchOrLinearSize > 0 ? std::max<size_t>( pitchOrLinearSize, minDataSize ) : minDataSize;
		if( 128 + minDataSize > ddsSize )
			return false;

		outRGBA.assign( static_cast<size_t>( outWidth ) * outHeight * 4, 0 );

		// Decode into a padded buffer when dimensions are not multiples of 4
		const int paddedW = static_cast<int>( blocksX * 4 );
		const int paddedH = static_cast<int>( blocksY * 4 );
		std::vector<byte> padded( static_cast<size_t>( paddedW ) * paddedH * 4, 0 );
		const int stride = paddedW * 4;

		for( size_t by = 0; by < blocksY; ++by )
		{
			for( size_t bx = 0; bx < blocksX; ++bx )
			{
				const byte* blk = pPixels + ( by * blocksX + bx ) * blockBytes;
				byte* dst = padded.data() + ( by * 4 ) * stride + ( bx * 4 ) * 4;
				if( fourCC == FOURCC_DXT1 )
					DecodeDXT1Block( blk, dst, stride );
				else if( fourCC == FOURCC_DXT3 )
					DecodeDXT3Block( blk, dst, stride );
				else
					DecodeDXT5Block( blk, dst, stride );
			}
		}

		for( int y = 0; y < outHeight; ++y )
		{
			std::memcpy( outRGBA.data() + static_cast<size_t>( y ) * outWidth * 4,
				padded.data() + static_cast<size_t>( y ) * stride,
				static_cast<size_t>( outWidth ) * 4 );
		}

		outConsumedBytes = std::min( ddsSize, 128 + frameDataSize );
		return true;
	}

	// Uncompressed RGB/RGBA DDS
	studiomdl::dds::Image image;
	std::string err;
	if( studiomdl::dds::Parse( pDDS, ddsSize, image, err ) && !image.isBC7 )
	{
		outWidth = image.width;
		outHeight = image.height;
		outRGBA = std::move( image.data );
		const uint32_t bitCount = ReadU32LE( pDDS, 88 );
		const size_t minBytes = static_cast<size_t>( outWidth ) * outHeight * std::max<uint32_t>( 1, bitCount / 8 );
		const size_t frameDataSize = pitchOrLinearSize > 0 ? pitchOrLinearSize : minBytes;
		outConsumedBytes = std::min( ddsSize, 128 + frameDataSize );
		return true;
	}

	return false;
}

bool LoadSpriteDDSInternal( byte* pIn, size_t bufferSize, msprite_t*& pSprite )
{
	if( bufferSize < sizeof( dsprite_t ) )
		return false;

	const dsprite_t* pHeader = reinterpret_cast<const dsprite_t*>( pIn );
	const int iNumFrames = LittleValue( pHeader->numframes );
	if( iNumFrames < 1 )
		return false;

	const size_t size = sizeof( msprite_t ) + ( sizeof( mspriteframedesc_t ) * ( iNumFrames - 1 ) );
	pSprite = reinterpret_cast<msprite_t*>( new byte[ size ] );
	memset( pSprite, 0, size );

	pSprite->type = LittleEnumValue( pHeader->type );
	pSprite->texFormat = LittleEnumValue( pHeader->texFormat );
	pSprite->maxwidth = LittleValue( pHeader->width );
	pSprite->maxheight = LittleValue( pHeader->height );
	pSprite->numframes = iNumFrames;
	pSprite->beamlength = LittleValue( pHeader->beamlength );

	const byte* pCur = pIn + sizeof( dsprite_t );
	const byte* pEnd = pIn + bufferSize;

	for( int iFrame = 0; iFrame < iNumFrames; ++iFrame )
	{
		if( pCur >= pEnd )
			return false;

		int iWidth = 0;
		int iHeight = 0;
		std::vector<byte> rgba;
		size_t consumed = 0;

		if( !DecodeDDSToRGBA( pCur, static_cast<size_t>( pEnd - pCur ), iWidth, iHeight, rgba, consumed ) )
			return false;

		mspriteframe_t* pSpriteFrame = new mspriteframe_t;
		memset( pSpriteFrame, 0, sizeof( mspriteframe_t ) );

		pSpriteFrame->width = iWidth;
		pSpriteFrame->height = iHeight;
		pSpriteFrame->up = static_cast<float>( iHeight / 2 );
		pSpriteFrame->down = static_cast<float>( iHeight / 2 - iHeight );
		pSpriteFrame->left = static_cast<float>( -( iWidth / 2 ) );
		pSpriteFrame->right = static_cast<float>( -( iWidth / 2 ) + iWidth );

		glGenTextures( 1, &pSpriteFrame->gl_texturenum );
		glBindTexture( GL_TEXTURE_2D, pSpriteFrame->gl_texturenum );
		glTexImage2D( GL_TEXTURE_2D, 0, GL_RGBA, iWidth, iHeight, 0, GL_RGBA, GL_UNSIGNED_BYTE, rgba.data() );
		glTexEnvf( GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_MODULATE );
		glTexParameteri( GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR );
		glTexParameteri( GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR );
		glTexParameteri( GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_REPEAT );
		glTexParameteri( GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_REPEAT );

		pSprite->frames[ iFrame ].type = spriteframetype_t::SINGLE;
		pSprite->frames[ iFrame ].frameptr = pSpriteFrame;

		pCur += consumed;
	}

	return true;
}

bool LoadSpriteInternal( byte* pIn, size_t bufferSize, msprite_t*& pSprite )
{
	assert( pIn );

	if( bufferSize < sizeof( dsprite_t ) )
		return false;

	dsprite_t* pHeader = reinterpret_cast<dsprite_t*>( pIn );

	if( LittleValue( pHeader->ident ) != SPRITE_ID )
		return false;

	const int version = LittleValue( pHeader->version );

	if( version == 3 )
		return LoadSpriteDDSInternal( pIn, bufferSize, pSprite );

	if( version != SPRITE_VERSION )
		return false;

	//Offset in the buffer where the frames are located
	size_t uiFrameOffset = 0;

	byte* pPalette = nullptr;

	if( *reinterpret_cast<short*>( pHeader + 1 ) == PALETTE_ENTRIES )
	{
		pPalette = reinterpret_cast<byte*>( reinterpret_cast<short*>( pHeader + 1 ) + 1 );

		uiFrameOffset = ( pPalette + PALETTE_SIZE ) - pIn;
	}
	else
	{
		return false;
	}

	const TexFormat::TexFormat texFormat = LittleEnumValue( pHeader->texFormat );

	byte convertedPalette[ PALETTE_ENTRIES * 4 ];

	Convert8To32Bit( pPalette, convertedPalette, texFormat );

	const int iNumFrames = LittleValue( pHeader->numframes );

	const size_t size = sizeof( msprite_t ) + ( sizeof( mspriteframedesc_t ) * iNumFrames - 1 );

	pSprite = reinterpret_cast<msprite_t*>( new byte[ size ] );

	memset( pSprite, 0, size );

	pSprite->type		= LittleEnumValue( pHeader->type );
	pSprite->texFormat	= texFormat;
	pSprite->maxwidth	= LittleValue( pHeader->width );
	pSprite->maxheight	= LittleValue( pHeader->height );
	pSprite->numframes	= iNumFrames;
	pSprite->beamlength	= LittleValue( pHeader->beamlength );
	//TODO: sync type

	//Load frames

	spriteframetype_t* pType = reinterpret_cast<spriteframetype_t*>( pIn + uiFrameOffset );

	for( int iFrame = 0; iFrame < iNumFrames; ++iFrame )
	{
		const spriteframetype_t type = LittleEnumValue( *pType );
		
		pSprite->frames[ iFrame ].type = type;

		if( type == spriteframetype_t::SINGLE )
		{
			pType = reinterpret_cast<spriteframetype_t*>( LoadSpriteFrame( reinterpret_cast<byte*>( pType + 1 ), &pSprite->frames[ iFrame ].frameptr, iFrame, convertedPalette ) );
		}
		else
		{
			pType = reinterpret_cast<spriteframetype_t*>( LoadSpriteGroup( reinterpret_cast<byte*>( pType + 1 ), &pSprite->frames[ iFrame ].frameptr, iFrame, convertedPalette ) );
		}
	}

	return true;
}
}

/**
*	hw.dll's frame loader (sub_180937730) compares the sprite's name with this one and replaces the file's vertical origin
*	(64 of 128) by 120: the flame stands on its origin instead of being centered on it (Vulcanus-9's burning blade).
*/
void ApplyFlame3Origin( const char* const pszFilename, msprite_t* pSprite )
{
	static const std::string FLAME3_NAME = "sprites/flame3.spr";
	const int FLAME3_ORIGIN_Y = 120;

	std::string szName = pszFilename;

	for( char& c : szName )
	{
		c = c == '\\' ? '/' : static_cast<char>( tolower( static_cast<unsigned char>( c ) ) );
	}

	if( szName.size() < FLAME3_NAME.size() || szName.compare( szName.size() - FLAME3_NAME.size(), FLAME3_NAME.size(), FLAME3_NAME ) != 0 )
		return;

	for( int iFrame = 0; iFrame < pSprite->numframes; ++iFrame )
	{
		if( pSprite->frames[ iFrame ].type != spriteframetype_t::SINGLE )
			continue;

		mspriteframe_t* const pFrame = pSprite->frames[ iFrame ].frameptr;

		pFrame->up = static_cast<float>( FLAME3_ORIGIN_Y );
		pFrame->down = static_cast<float>( FLAME3_ORIGIN_Y - pFrame->height );
	}
}

bool LoadSprite( const char* const pszFilename, msprite_t*& pSprite )
{
	assert( pszFilename );

	pSprite = nullptr;

	FILE* pFile = utf8_fopen( pszFilename, "rb" );

	if( !pFile )
		return false;

	const auto pos = ftell( pFile );
	fseek( pFile, 0, SEEK_END );
	const auto size = ftell( pFile );
	fseek( pFile, pos, SEEK_SET );

	std::unique_ptr<byte[]> pBuffer = std::make_unique<byte[]>( size );

	bool bSuccess = fread( pBuffer.get(), size, 1, pFile ) == 1;

	fclose( pFile );

	if( bSuccess )
	{
		bSuccess = LoadSpriteInternal( pBuffer.get(), static_cast<size_t>( size ), pSprite );
	}

	if( bSuccess )
	{
		ApplyFlame3Origin( pszFilename, pSprite );
	}

	if( !bSuccess )
	{
		FreeSprite( pSprite );
		pSprite = nullptr;
	}

	return bSuccess;
}

void FreeSprite( msprite_t* pSprite )
{
	if( !pSprite )
		return;

	for( int iFrame = 0; iFrame < pSprite->numframes; ++iFrame )
	{
		if( pSprite->frames[ iFrame ].type == spriteframetype_t::SINGLE )
		{
			delete pSprite->frames[ iFrame ].frameptr;
		}
		else
		{
			mspritegroup_t* pGroup = reinterpret_cast<mspritegroup_t*>( pSprite->frames[ iFrame ].frameptr );

			if( pGroup )
			{
				delete[] pGroup->intervals;

				for( int iGroupFrame = 0; iGroupFrame < pGroup->numframes; ++iGroupFrame )
				{
					delete pGroup->frames[ iGroupFrame ];
				}

				delete pGroup;
			}
		}
	}

	delete[] pSprite;
}
}