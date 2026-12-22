#ifndef GAME_ENTITY_CSOGAMETABLES_H
#define GAME_ENTITY_CSOGAMETABLES_H

#include <cstddef>
#include <cstdint>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

namespace csoarc
{
class GameArchives;
}

/**
*	The game's tables, each file read from the viewer's data/<path>, data/<archive root>/<path>, then the archives of
*	the mounted install (tools/gen_skin_configs.py writes the weapon paint table as json).
*/
namespace cso
{
/**
*	A record of the hand texture table (hw.dll build 10977 off_18175B0F0, 40 byte records): the model texture it replaces,
*	the file suffix in gfx/tattoo, the texture height that selects the coordinate size, that size, and an offset.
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
*	hw.dll's hand texture table and where it came from.
*/
struct HandTextureTable
{
	std::vector<HandTextureType> types;
	std::string source;		//!< Where the records came from, for the log.
	std::string warning;	//!< What went wrong (scan failed, bad file), empty if nothing.
};

/**
*	Reads the hand texture table from hw.dll with the layout of data/csomv/engine_handtextures.json (layout:
*	engines/README.md), else takes the file's "fallback" records. Without a usable data file the table is empty (no
*	character hands). tools/scan_hw_dll.py --hands does the same scan.
*	@param jsonFileName The data file.
*	@param hwDllFileName The mounted install's Bin/hw.dll, read only (never opened for writing); empty or missing: the
*	fallback records.
*/
HandTextureTable LoadHandTextureTable( const std::string& jsonFileName, const std::string& hwDllFileName );

/**
*	Builds the character hands table from the game's files:
*	gfx/tattoo/tattoo.cso (TEA; plain gfx/tattoo/tattoo.csv if missing) for the characters and tattoos,
*	resource/Item.csv and resource/cso_<language>.txt (the install's locale) for their names and titles,
*	and the archive index for the gfx/tattoo/<resource>_<type>.tga/.dds files that exist.
*	@param types The hand texture records (LoadHandTextureTable), copied to the table.
*	@return Whether the tattoo table was found and had any row.
*/
bool LoadCharacterHandsTable( const csoarc::GameArchives& archives, const std::vector<HandTextureType>& types, CharacterHandsTable& table );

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
*	A weapon of resource/Item.csv: an "Equipment" row, by its InGameID (the client's weapon id).
*/
struct WeaponItem
{
	/**
	*	Item.csv "Category" of a melee weapon (the file's note: pistol 1, shotgun 2, SMG 3, rifle 4, machine gun 5,
	*	equipment 6, class 7, passive 8, active 9, melee 11). KR and TW: InGameIDs 4000-4133, no id in two categories.
	*/
	static constexpr int CATEGORY_MELEE = 11;

	std::string name;	//!< Item.csv name, e.g. "xm1014snow".
	std::string title;	//!< Display name from the locale's cso_<language>.txt (UTF-8), may be empty.
	std::vector<int> itemIds;	//!< Every "Equipment" row's ;ID (item number) with this InGameID, lowest first.
	int iCategory = 0;	//!< "Category" of the lowest ;ID row, 0 if not a number.

	bool IsMelee() const { return iCategory == CATEGORY_MELEE; }
};

struct WeaponItemTable
{
	std::string file;	//!< Where it was read from, empty if not found.

	std::unordered_map<int, WeaponItem> byInGameId;	//!< The first "Equipment" row (lowest ;ID) of each InGameID.

	const WeaponItem* Find( int iInGameId ) const
	{
		const auto it = byInGameId.find( iInGameId );
		return it != byInGameId.end() ? &it->second : nullptr;
	}
};

/**
*	Builds the weapon table from resource/Item.csv (Name, ClassName "Equipment", Category, InGameID) and
*	resource/cso_<language>.txt.
*	@return Whether any weapon row was found.
*/
bool LoadWeaponItemTable( const csoarc::GameArchives& archives, WeaponItemTable& table );

/**
*	Model slots of a weapon record, in hw.dll's order: view, player, world, shop.
*/
enum WeaponModelSlot
{
	WEAPON_MODEL_V = 0,
	WEAPON_MODEL_P,
	WEAPON_MODEL_W,
	WEAPON_MODEL_S,
	WEAPON_MODEL_COUNT
};

/**
*	A weapons/<file>.json record (hw.dll sub_180B51180, 1008 byte records), the parts the viewer uses.
*/
struct WeaponData
{
	std::string file;			//!< Game name, e.g. "weapons/weapon_as50gs.json".
	int iInGameId = 0;			//!< "ingameID".
	std::string resourceName;	//!< "resourceName", e.g. "as50gs".
	std::string baseName;		//!< "baseWpnName", empty if none.

	//!< models/v_<modelName>.mdl etc. ("modelName", else "resourceName"; "vModelName" etc. replace one slot).
	std::string models[ WEAPON_MODEL_COUNT ];

	//!< models/v_<baseWpnName>.mdl etc., empty without "baseWpnName".
	std::string baseModels[ WEAPON_MODEL_COUNT ];

	bool bHasTexPrefix = false;
	std::string texPrefix;			//!< "texPrefix" (may be empty when present).
	bool bHasVModelTexPrefix = false;
	std::string vModelTexPrefix;	//!< "vModelTexPrefix" (present and empty: the view model gets no skin entry).

	int iDrawSeq = 0;			//!< "drawSeq": the view model's draw sequence.
	std::string pAnimSeq;		//!< "pAnimSeq": the player animation extension.
	std::string spriteName;		//!< "spriteName", empty if none.
};

/**
*	A skin model hw.dll's sub_180550D40 appends to the skin model table at run time from a weapon record: a model name
*	without a file of its own, drawn with the base model and its textures renamed to <texturePrefix><texture name>.
*/
struct WeaponSkinModel
{
	std::string model;			//!< e.g. "models/p_as50gs.mdl".
	std::string baseModel;		//!< e.g. "models/p_as50g.mdl".
	std::string texturePrefix;	//!< e.g. "as50gs_"; empty = same textures.
	int iInGameId = 0;
	std::string file;			//!< The weapon record's game name.
};

/**
*	The InGameIDs hw.dll's weapons/*.json loader keeps: the case labels of its switch on "ingameID" (KR build 11002
*	sub_180B5A880); the default logs "Not Enabled %s." and drops the record. A new weapon's json can ship before the
*	hw.dll that enables it (vsk94w 760 was dropped by build 10977).
*/
struct WeaponIdFilter
{
	bool bActive = false;							//!< False: every id is kept (no data file).
	std::vector<std::pair<int, int>> ranges;		//!< Inclusive.
	std::string source;								//!< Where the ranges came from, for the log.
	std::string warning;							//!< What went wrong (scan failed, bad file), empty if nothing.

	bool IsEnabled( int iInGameId ) const;
};

/**
*	Reads the ids from hw.dll with the signatures of data/csomv/engine_weapondata.json (layout: engines/README.md), else takes
*	the file's "fallback" ranges. Without a usable data file the filter is off. tools/scan_hw_dll.py does the same scan.
*	@param jsonFileName The data file.
*	@param hwDllFileName The mounted install's Bin/hw.dll, read only (never opened for writing); empty or missing: the
*	fallback ranges.
*/
WeaponIdFilter LoadWeaponIdFilter( const std::string& jsonFileName, const std::string& hwDllFileName );

struct WeaponDataTable
{
	std::string file;	//!< What was read, empty if nothing.
	std::string idFilter;	//!< WeaponIdFilter::source of the filter used.

	std::vector<WeaponData> weapons;			//!< By InGameID.
	std::vector<WeaponSkinModel> skinModels;	//!< In the order hw.dll appends them (4 slots per weapon with a texPrefix).
};

/**
*	Reads every weapons/*.json of the mounted install (lstrike/common/weapons/ in the KR packages), like hw.dll
*	sub_180B51180: files with "combo_data" and "comboGuideOnly" true and records the filter drops are skipped.
*	Then derives the run-time skin models like sub_180550D40: for each record with "texPrefix", the v, p, w and s models
*	are skin models of the baseWpnName models; the view model takes "vModelTexPrefix" when present (none when it is
*	empty), the others "texPrefix".
*	@return Whether any record was read.
*/
bool LoadWeaponDataTable( const csoarc::GameArchives& archives, const WeaponIdFilter& filter, WeaponDataTable& table );

/**
*	resource/WeaponPaint/WeaponPaint_ItemID.csv (hw.dll sub_1806FCE60 -> sub_1806FC7E0): weapon item number (Item.csv ;ID,
*	not InGameID) -> the paint item numbers it lists: hw.dll's WeaponPaintItemTable (vtable 0x1812B6190). The game
*	server replaces it (Packet_Metadata index 6, sub_180C489F0); the viewer prefers its capture,
*	data/csomv/metadata/WeaponPaints.json, which fills the same struct.
*/
struct WeaponPaintItemTable
{
	std::string file;	//!< Where it was read from, empty if not found.

	std::unordered_map<int, std::vector<int>> paintsByItemId;
	std::unordered_set<int> listedPaints;	//!< Every paint any row lists (the generic paints).

	bool IsListed( int iPaint ) const { return listedPaints.count( iPaint ) != 0; }

	/**
	*	Whether a row of any of itemIds lists iPaint.
	*/
	bool Allows( const std::vector<int>& itemIds, int iPaint ) const;
};

bool LoadWeaponPaintItemTable( const csoarc::GameArchives& archives, WeaponPaintItemTable& table );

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
