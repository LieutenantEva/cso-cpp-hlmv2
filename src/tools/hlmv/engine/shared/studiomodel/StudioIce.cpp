#include <cassert>
#include <cstring>

#include "graphics/Palette.h"

#include "StudioIce.h"

namespace studiomdl
{
namespace
{
const int ice_smod[ 4 ][ 4 ] =
{
	{ 333, 313, 505, 369 },
	{ 379, 375, 319, 391 },
	{ 361, 445, 451, 397 },
	{ 397, 425, 395, 505 }
};

const int ice_sxor[ 4 ][ 4 ] =
{
	{ 0x83, 0x85, 0x9b, 0xcd },
	{ 0xcc, 0xa7, 0xad, 0x41 },
	{ 0x4b, 0x2e, 0xd4, 0x33 },
	{ 0xea, 0xcb, 0x2e, 0x04 }
};

const uint32_t ice_pbox[ 32 ] =
{
	0x00000001, 0x00000080, 0x00000400, 0x00002000,
	0x00080000, 0x00200000, 0x01000000, 0x40000000,
	0x00000008, 0x00000020, 0x00000100, 0x00004000,
	0x00010000, 0x00800000, 0x04000000, 0x20000000,
	0x00000004, 0x00000010, 0x00000200, 0x00008000,
	0x00020000, 0x00400000, 0x08000000, 0x10000000,
	0x00000002, 0x00000040, 0x00000800, 0x00001000,
	0x00040000, 0x00100000, 0x02000000, 0x80000000
};

const int ice_keyrot[ 16 ] = { 0, 1, 2, 3, 2, 1, 3, 0, 1, 3, 2, 0, 3, 1, 0, 2 };

/*
*	ICE keys used by hw.dll (0x18175D920 / 0x18175D940), selected by Mod_SetStudioKey (0x180BC0540).
*/
const uint8_t StudioKeySet0[ 32 ] =	//Version 20
{
	0x32, 0xA6, 0x21, 0xE0, 0xAB, 0x6B, 0xF4, 0x2C, 0x93, 0xC6, 0xF1, 0x96, 0xFB, 0x38, 0x75, 0x68,
	0xBA, 0x70, 0x13, 0x86, 0xE0, 0xB3, 0x71, 0xF4, 0xE3, 0x9B, 0x07, 0x22, 0x0C, 0xFE, 0x88, 0x3A
};

const uint8_t StudioKeySet1[ 32 ] =	//Version 21
{
	0x22, 0x7A, 0x19, 0x6F, 0x7B, 0x86, 0x7D, 0xE0, 0x8C, 0xC6, 0xF1, 0x96, 0xFB, 0x38, 0x75, 0x68,
	0x88, 0x7A, 0x78, 0x86, 0x78, 0x86, 0x67, 0x70, 0xD9, 0x91, 0x07, 0x3A, 0x14, 0x74, 0xFE, 0x22
};

uint32_t gf_mult( uint32_t a, uint32_t b, const uint32_t m )
{
	uint32_t res = 0;

	while( b )
	{
		if( b & 1 )
			res ^= a;

		a <<= 1;
		b >>= 1;

		if( a >= 256 )
			a ^= m;
	}

	return res;
}

uint32_t gf_exp7( const uint32_t b, const uint32_t m )
{
	if( b == 0 )
		return 0;

	uint32_t x = gf_mult( b, b, m );
	x = gf_mult( b, x, m );
	x = gf_mult( x, x, m );
	return gf_mult( b, x, m );
}

uint32_t ice_perm32( uint32_t x )
{
	uint32_t res = 0;
	const uint32_t* pbox = ice_pbox;

	while( x )
	{
		if( x & 1 )
			res |= *pbox;

		++pbox;
		x >>= 1;
	}

	return res;
}

struct IceSboxes
{
	uint32_t sbox[ 4 ][ 1024 ];

	IceSboxes()
	{
		for( int i = 0; i < 1024; ++i )
		{
			const int col = ( i >> 1 ) & 0xff;
			const int row = ( i & 0x1 ) | ( ( i & 0x200 ) >> 8 );

			sbox[ 0 ][ i ] = ice_perm32( gf_exp7( col ^ ice_sxor[ 0 ][ row ], ice_smod[ 0 ][ row ] ) << 24 );
			sbox[ 1 ][ i ] = ice_perm32( gf_exp7( col ^ ice_sxor[ 1 ][ row ], ice_smod[ 1 ][ row ] ) << 16 );
			sbox[ 2 ][ i ] = ice_perm32( gf_exp7( col ^ ice_sxor[ 2 ][ row ], ice_smod[ 2 ][ row ] ) << 8 );
			sbox[ 3 ][ i ] = ice_perm32( gf_exp7( col ^ ice_sxor[ 3 ][ row ], ice_smod[ 3 ][ row ] ) );
		}
	}
};

const IceSboxes& GetSboxes()
{
	static const IceSboxes sboxes;
	return sboxes;
}

template<typename SUBKEY>
uint32_t ice_f( const uint32_t p, const SUBKEY& sk )
{
	const auto& s = GetSboxes().sbox;

	//Left half expansion
	const uint32_t tl = ( ( p >> 16 ) & 0x3ff ) | ( ( ( p >> 14 ) | ( p << 18 ) ) & 0xffc00 );
	//Right half expansion
	const uint32_t tr = ( p & 0x3ff ) | ( ( p << 2 ) & 0xffc00 );

	//Perform the salt permutation
	uint32_t al = sk.val[ 2 ] & ( tl ^ tr );
	uint32_t ar = al ^ tr;
	al ^= tl;

	al ^= sk.val[ 0 ];	//XOR with the subkey
	ar ^= sk.val[ 1 ];

	//S-box lookup and permutation
	return s[ 0 ][ al >> 10 ] | s[ 1 ][ al & 0x3ff ] | s[ 2 ][ ar >> 10 ] | s[ 3 ][ ar & 0x3ff ];
}

uint32_t ReadBE32( const uint8_t* p )
{
	return ( static_cast<uint32_t>( p[ 0 ] ) << 24 ) | ( static_cast<uint32_t>( p[ 1 ] ) << 16 ) | ( static_cast<uint32_t>( p[ 2 ] ) << 8 ) | p[ 3 ];
}

void WriteBE32( uint8_t* p, const uint32_t v )
{
	p[ 0 ] = static_cast<uint8_t>( v >> 24 );
	p[ 1 ] = static_cast<uint8_t>( v >> 16 );
	p[ 2 ] = static_cast<uint8_t>( v >> 8 );
	p[ 3 ] = static_cast<uint8_t>( v );
}

/**
*	@return Whether [ offset, offset + size ) lies within a buffer of uiBufferSize bytes.
*/
bool InBounds( const int offset, const size_t size, const size_t uiBufferSize )
{
	return offset >= 0 && static_cast<size_t>( offset ) <= uiBufferSize && size <= uiBufferSize - static_cast<size_t>( offset );
}
}

CIceKey::CIceKey( const int iLevel )
{
	assert( iLevel >= 1 && iLevel <= MAX_LEVEL );

	m_iSize = iLevel < 1 ? 1 : ( iLevel > MAX_LEVEL ? MAX_LEVEL : iLevel );
	m_iRounds = m_iSize * 16;
}

void CIceKey::ScheduleBuild( uint16_t* kb, const int n, const int* keyrot )
{
	for( int i = 0; i < 8; ++i )
	{
		const int kr = keyrot[ i ];
		Subkey& isk = m_Keysched[ n + i ];

		isk.val[ 0 ] = isk.val[ 1 ] = isk.val[ 2 ] = 0;

		for( int j = 0; j < 15; ++j )
		{
			uint32_t& curr_sk = isk.val[ j % 3 ];

			for( int k = 0; k < 4; ++k )
			{
				uint16_t& curr_kb = kb[ ( kr + k ) & 3 ];
				const int bit = curr_kb & 1;

				curr_sk = ( curr_sk << 1 ) | bit;
				curr_kb = static_cast<uint16_t>( ( curr_kb >> 1 ) | ( ( bit ^ 1 ) << 15 ) );
			}
		}
	}
}

void CIceKey::Set( const uint8_t* pKey )
{
	for( int i = 0; i < m_iSize; ++i )
	{
		uint16_t kb[ 4 ];

		for( int j = 0; j < 4; ++j )
			kb[ 3 - j ] = static_cast<uint16_t>( ( pKey[ i * 8 + j * 2 ] << 8 ) | pKey[ i * 8 + j * 2 + 1 ] );

		ScheduleBuild( kb, i * 8, ice_keyrot );
		ScheduleBuild( kb, m_iRounds - 8 - i * 8, &ice_keyrot[ 8 ] );
	}
}

void CIceKey::Encrypt( const uint8_t* pIn, uint8_t* pOut ) const
{
	uint32_t l = ReadBE32( pIn );
	uint32_t r = ReadBE32( pIn + 4 );

	for( int i = 0; i < m_iRounds; i += 2 )
	{
		l ^= ice_f( r, m_Keysched[ i ] );
		r ^= ice_f( l, m_Keysched[ i + 1 ] );
	}

	WriteBE32( pOut, r );
	WriteBE32( pOut + 4, l );
}

void CIceKey::Decrypt( const uint8_t* pIn, uint8_t* pOut ) const
{
	uint32_t l = ReadBE32( pIn );
	uint32_t r = ReadBE32( pIn + 4 );

	for( int i = m_iRounds - 1; i > 0; i -= 2 )
	{
		l ^= ice_f( r, m_Keysched[ i ] );
		r ^= ice_f( l, m_Keysched[ i - 1 ] );
	}

	WriteBE32( pOut, r );
	WriteBE32( pOut + 4, l );
}

void IceDecryptBuffer( const CIceKey& key, uint8_t* pData, size_t uiSize )
{
	//Mirrors hw.dll 0x180BC03E0
	while( uiSize > 0 )
	{
		const size_t uiChunk = uiSize < 1024 ? uiSize : 1024;

		if( uiChunk & 7 )
			return;

		for( size_t uiOffset = 0; uiOffset < uiChunk; uiOffset += 8 )
			key.Decrypt( pData + uiOffset, pData + uiOffset );

		pData += uiChunk;
		uiSize -= uiChunk;
	}
}

int DecryptStudioHeader( studiohdr_t& header, const size_t uiSize )
{
	if( !IsEncryptedStudioVersion( header.version ) )
		return 0;

	CIceKey key( 4 );

	key.Set( header.version == STUDIO_VERSION_ICE_KEY0 ? StudioKeySet0 : StudioKeySet1 );

	byte* const pData = header.GetData();

	int iSkipped = 0;

	//Textures: 8 bit pixels followed by the 256 color palette
	if( header.numtextures > 0 && InBounds( header.textureindex, static_cast<size_t>( header.numtextures ) * sizeof( mstudiotexture_t ), uiSize ) )
	{
		mstudiotexture_t* const pTextures = header.GetTextures();

		for( int i = 0; i < header.numtextures; ++i )
		{
			const auto& texture = pTextures[ i ];

			if( texture.width <= 0 || texture.height <= 0 )
				continue;

			const size_t uiTexSize = static_cast<size_t>( texture.width ) * static_cast<size_t>( texture.height ) + PALETTE_SIZE;

			if( !InBounds( texture.index, uiTexSize, uiSize ) )
			{
				++iSkipped;
				continue;
			}

			IceDecryptBuffer( key, pData + texture.index, uiTexSize );
		}
	}
	else if( header.numtextures > 0 )
	{
		++iSkipped;
	}

	//Vertex positions of every model
	if( header.numbodyparts > 0 && InBounds( header.bodypartindex, static_cast<size_t>( header.numbodyparts ) * sizeof( mstudiobodyparts_t ), uiSize ) )
	{
		for( int i = 0; i < header.numbodyparts; ++i )
		{
			const auto& bodypart = header.GetBodyparts()[ i ];

			if( bodypart.nummodels <= 0 )
				continue;

			if( !InBounds( bodypart.modelindex, static_cast<size_t>( bodypart.nummodels ) * sizeof( mstudiomodel_t ), uiSize ) )
			{
				++iSkipped;
				continue;
			}

			const auto* const pModels = reinterpret_cast<const mstudiomodel_t*>( pData + bodypart.modelindex );

			for( int j = 0; j < bodypart.nummodels; ++j )
			{
				const auto& model = pModels[ j ];

				if( model.numverts <= 0 )
					continue;

				const size_t uiVertSize = static_cast<size_t>( model.numverts ) * sizeof( glm::vec3 );

				if( !InBounds( model.vertindex, uiVertSize, uiSize ) )
				{
					++iSkipped;
					continue;
				}

				IceDecryptBuffer( key, pData + model.vertindex, uiVertSize );
			}
		}
	}
	else if( header.numbodyparts > 0 )
	{
		++iSkipped;
	}

	//hw.dll treats the decrypted data as version 10
	header.version = STUDIO_VERSION;

	return iSkipped;
}

static_assert( sizeof( mstudiotexture_t ) == 80, "mstudiotexture_t must match the file layout" );
static_assert( sizeof( mstudiobodyparts_t ) == 76, "mstudiobodyparts_t must match the file layout" );
static_assert( sizeof( mstudiomodel_t ) == 112, "mstudiomodel_t must match the file layout" );
static_assert( sizeof( glm::vec3 ) == 12, "Vertex positions are 12 bytes" );
}
