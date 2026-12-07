#ifndef ENGINE_SHARED_STUDIOMODEL_STUDIOICE_H
#define ENGINE_SHARED_STUDIOMODEL_STUDIOICE_H

#include <cstddef>
#include <cstdint>

#include "studio.h"

/**
*	@file
*
*	Counter-Strike Online studio model versions 20 and 21.
*
*	These have the version 10 layout, but parts of the data are encrypted with the ICE block cipher (level 4: 64 rounds,
*	32 byte key, ECB). hw.dll (Mod_LoadStudioModel) selects ICE key set 0 for version 20 and key set 1 for version 21,
*	then decrypts in place:
*	- the 8 bit pixels + palette of every texture: width * height + 768 bytes at mstudiotexture_t::index;
*	- the vertex positions of every model: 12 * numverts bytes at mstudiomodel_t::vertindex.
*	Normals, triangle commands and bone indices are not encrypted.
*	Each buffer is processed in 1024 byte chunks. A chunk whose length is not a multiple of 8 (only the last one can be)
*	stops decryption, and the rest of that buffer stays as it is.
*	Once decrypted the data is an ordinary version 10 model, which is also how hw.dll treats it.
*/

namespace studiomdl
{
/**
*	@brief The ICE block cipher (Matthew Kwan's reference design), 8 byte blocks, big endian words.
*/
class CIceKey final
{
public:
	static constexpr int MAX_LEVEL = 4;

	/**
	*	@param iLevel Level of the cipher, 1 to MAX_LEVEL. Level n uses 16 * n rounds and a key of 8 * n bytes.
	*/
	explicit CIceKey( int iLevel );

	size_t KeySize() const { return static_cast<size_t>( m_iSize ) * 8; }

	/**
	*	@param pKey KeySize() bytes.
	*/
	void Set( const uint8_t* pKey );

	void Encrypt( const uint8_t* pIn, uint8_t* pOut ) const;
	void Decrypt( const uint8_t* pIn, uint8_t* pOut ) const;

private:
	void ScheduleBuild( uint16_t* kb, int n, const int* keyrot );

private:
	struct Subkey
	{
		uint32_t val[ 3 ];
	};

	int m_iSize;
	int m_iRounds;

	Subkey m_Keysched[ 16 * MAX_LEVEL ]{};
};

/**
*	@return Whether the given header version is one of the encrypted Counter-Strike Online versions (20, 21).
*/
inline bool IsEncryptedStudioVersion( const int iVersion )
{
	return iVersion == STUDIO_VERSION_ICE_KEY0 || iVersion == STUDIO_VERSION_ICE_KEY1;
}

/**
*	@brief Decrypts a buffer in place like hw.dll does: 1024 byte chunks, stops at a chunk that is not a multiple of 8 bytes.
*/
void IceDecryptBuffer( const CIceKey& key, uint8_t* pData, size_t uiSize );

/**
*	@brief Decrypts a version 20 or 21 studio header (main or texture file) in place and sets its version to STUDIO_VERSION.
*	Does nothing for other versions.
*	@param uiSize Size of the buffer holding the header, used to check offsets.
*	@return Number of regions that lay outside the buffer and were left alone (0 for a valid file).
*/
int DecryptStudioHeader( studiohdr_t& header, size_t uiSize );
}

#endif //ENGINE_SHARED_STUDIOMODEL_STUDIOICE_H
