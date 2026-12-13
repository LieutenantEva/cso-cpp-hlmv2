#ifndef GAME_ENTITY_CSOGAMETABLES_H
#define GAME_ENTITY_CSOGAMETABLES_H

#include <cstddef>
#include <cstdint>
#include <string>
#include <unordered_map>
#include <vector>

namespace csoarc
{
class GameArchives;
}

/**
*	The game's tables, each file read from the viewer's data/<path>, data/<archive root>/<path>, then the archives of
*	the mounted install (the same data tools/gen_skin_configs.py writes as json).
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
*	Builds the character hands table from the game's files, like gen_skin_configs.py:
*	gfx/tattoo/tattoo.cso (TEA; plain gfx/tattoo/tattoo.csv if missing) for the characters and tattoos,
*	resource/Item.csv and resource/cso_<language>.txt (the install's locale) for their names and titles,
*	and the archive index for the gfx/tattoo/<resource>_<type>.tga/.dds files that exist.
*	@return Whether the tattoo table was found and had any row.
*/
bool LoadCharacterHandsTable( const csoarc::GameArchives& archives, CharacterHandsTable& table );

/**
*	One texture of a weapon paint: the model texture index and the image that replaces it.
*/
struct WeaponPaintTexture
{
	int iIndex = -1;
	std::string file;	//!< Game path, e.g. "resource/WeaponPaint/texture/ak47_redlight_v.bmp".
};

struct WeaponPaint
{
	int iId = 0;			//!< Paint item id (Item.csv).
	std::string name;		//!< Item.csv name, e.g. "WeaponPaint1".
	std::string title;		//!< Display name from the locale's cso_<language>.txt (UTF-8), may be empty.
	std::vector<WeaponPaintTexture> textures;
};

struct WeaponPaintTable
{
	std::string file;	//!< Where it was read from, empty if not found.

	//! Lowercase model file name ("v_ak47.mdl") -> its paints, by id.
	std::unordered_map<std::string, std::vector<WeaponPaint>> models;

	/**
	*	The paints of a model, by its file name (any folder, any case); null if it has none.
	*/
	const std::vector<WeaponPaint>* Find( const std::string& modelFileName ) const;
};

/**
*	Builds the weapon paint table from the game's files, like gen_skin_configs.py:
*	resource/WeaponPaint/WeaponPaint_Texture.csv (model file name, texture index, paint item id, file; the first row of
*	a (model, index, paint) key is kept, as hw.dll sub_1806FD0F0), names and titles from resource/Item.csv and
*	resource/cso_<language>.txt.
*	@return Whether the table was found and had any row.
*/
bool LoadWeaponPaintTable( const csoarc::GameArchives& archives, WeaponPaintTable& table );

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
