#ifndef GAME_ENTITY_CSOGAMETABLES_H
#define GAME_ENTITY_CSOGAMETABLES_H

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace csoarc
{
class GameArchives;
}

/**
*	Tables of a CSO install read straight from its archives (the same data tools/gen_skin_configs.py writes as json).
*/
namespace cso
{
/**
*	A record of the hand texture table (hw.dll off_18175B0F0): the model texture it replaces, the file suffix in
*	gfx/tattoo, the texture height that selects the coordinate size, that size, and an offset.
*/
struct HandTextureType
{
	std::string type;		//!< "MaleLong"
	std::string file;		//!< "MaleLong.tga"
	std::string texture;	//!< "cso_highq_hand__long_512.bmp"
	int iMatchHeight = 0;
	int iWidth = 0;
	int iHeight = 0;
	int iOffsetX = 0;
	int iOffsetY = 0;
};

struct CharacterHands
{
	int iId = 0;
	std::string resource;
	std::string name;
	std::string title;
	bool bTattooAble = false;
	std::vector<std::string> files;	//!< Types found in the archives (informational).
};

struct CharacterHandsTable
{
	std::string file;		//!< Where it was read from, empty if not found.
	std::vector<HandTextureType> types;
	std::vector<CharacterHands> entries;	//!< Characters, then tattoos.
};

/**
*	The 5 records of hw.dll's hand texture table.
*/
const std::vector<HandTextureType>& GetHandTextureTypes();

/**
*	Builds the character hands table of a mounted install, like gen_skin_configs.py:
*	gfx/tattoo/tattoo.cso (TEA; plain gfx/tattoo/tattoo.csv if missing) for the characters and tattoos,
*	resource/Item.csv and resource/cso_<language>.txt (the install's locale) for their names and titles,
*	and the archive index for the gfx/tattoo/<resource>_<type>.tga/.dds files that exist.
*	@return Whether the tattoo table was found and had any row.
*/
bool LoadCharacterHandsTable( const csoarc::GameArchives& archives, CharacterHandsTable& table );

/**
*	Decrypts a ".cso" table in place (hw.dll sub_180DB0420 -> sub_180DB0FB0: TEA, 32 rounds, 8-byte blocks) and drops
*	the trailing zero padding.
*/
void DecryptTable( std::vector<std::uint8_t>& data );

/**
*	Comma separated rows, read like Python's csv.reader (quotes, "" escapes, quoted line breaks).
*/
std::vector<std::vector<std::string>> ParseCsv( const std::string& text );

/**
*	Text of a game text file as UTF-8: UTF-16 with a byte order mark, otherwise CP949 (converted on Windows only).
*/
std::string DecodeGameText( const std::uint8_t* pData, std::size_t uiSize );
}

#endif //GAME_ENTITY_CSOGAMETABLES_H
