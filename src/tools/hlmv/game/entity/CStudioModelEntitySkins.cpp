/**
*	@file
*
*	Weapon paint and character hands of a studio model entity: textures the game replaces at draw time.
*
*	Weapon paint (hw.dll WeaponPaintItemTable): resource/WeaponPaint/WeaponPaint_Texture.csv maps (model file name,
*	texture index, paint item id) to an image. StudioSetupSkin (sub_1809A3D70) asks the table with the entity's paint
*	field (+796) for every texture it binds (sub_18054FF80 -> sub_1806FBB00 -> sub_1806FB640 -> sub_1806FB330); the
*	image is bound instead of the skin texture, with the model texture's coordinate size. A "$" in the paint file name
*	sets the render state, an "@NN" token an environment map. The viewer reads the rows of one model from the mounted
*	game's table (CSOGameTables.cpp) or from <model file stem>.weaponpaint.json (next to the model, or in
*	data/csomv/weaponpaints/).
*
*	Character hands (hw.dll sub_180B7C4F0, view model only): a texture named like one of the 5 records of the hand table
*	(after a leading "#WWWHHH", compared in lower case without extension) is replaced by
*	gfx/tattoo/<resource>_<record file>, where <resource> is the player's character or tattoo in gfx/tattoo/tattoo.cso.
*	If that file is missing the other 4 records are tried. A texture whose height is the record's iMatchHeight gets the
*	record's coordinate size (StudioDrawPoints_gpumesh, sub_180B7E4D0). The viewer reads the table from the mounted
*	game's own tables (CSOGameTables.cpp) or from data/csomv/character_hands.json, and lets the user pick the character.
*
*	A tattoo (tattooAble 1) smaller than 512x512 is only the forearm. sub_180B7CDC0 pastes it onto the bottom left of
*	a second image, but loads the tattoo's own file as that image, so nothing changes there. The viewer pastes it onto
*	the model's hand texture instead, which is what these images line up with.
*/
#include <algorithm>
#include <cctype>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <sstream>

#include "shared/Logging.h"

#include "shared/studiomodel/CStudioModel.h"
#include "shared/studiomodel/StudioEnvMap.h"

#include "utility/Json.h"
#include "engine/shared/sprite/CSprite.h"

#include "filesystem/CGameArchives.h"
#include "filesystem/DataLookup.h"

#include "CStudioModelEntity.h"

namespace
{
CStudioModelEntity::CharacterHandsTable g_CharacterHandsTable;
bool g_bCharacterHandsTableLoaded = false;

std::string g_CharacterHands;		//The selected character or tattoo, shared by every model.
int g_iLastWeaponPaint = 0;			//The last paint the user applied, applied again to the next model that has it.
bool g_bIgnoreWeaponPaintItems = false;	//Weapon Paint tab: list every paint of the model, whatever the weapon's paint list says.

std::string ToLower( std::string value )
{
	std::transform( value.begin(), value.end(), value.begin(), []( unsigned char c ) { return static_cast<char>( std::tolower( c ) ); } );
	return value;
}

bool ReadJsonFile( const std::string& fileName, util::JsonValue& root )
{
	std::ifstream file( std::filesystem::u8path( fileName ), std::ios::in | std::ios::binary );

	if( !file.is_open() )
		return false;

	std::ostringstream content;
	content << file.rdbuf();

	std::string error;

	if( !util::JsonValue::Parse( content.str(), root, &error ) )
	{
		Warning( "Failed to parse '%s': %s\n", fileName.c_str(), error.c_str() );
		return false;
	}

	if( !root.IsObject() )
	{
		Warning( "'%s': expected an object\n", fileName.c_str() );
		return false;
	}

	return true;
}

/**
*	sub_180B7BFD0: equal up to the last '.' of each name.
*/
bool EqualWithoutExtension( const std::string& lhs, const std::string& rhs )
{
	const auto lhsDot = lhs.find_last_of( '.' );
	const auto rhsDot = rhs.find_last_of( '.' );

	return lhs.substr( 0, lhsDot ) == rhs.substr( 0, rhsDot );
}

std::string ReplaceExtension( const std::string& fileName, const char* pszExtension )
{
	const auto dot = fileName.find_last_of( '.' );
	return ( dot != std::string::npos ? fileName.substr( 0, dot ) : fileName ) + pszExtension;
}

/**
*	The install and locale the archives are mounted with, empty if none: the table is read again when it changes.
*/
std::string GetArchivesMountKey()
{
	const auto& archives = filesystem::CGameArchives::Instance();

	if( !archives.IsMounted() )
		return {};

	return archives.GetArchives().Root() + '|' + archives.GetArchives().Locale();
}

std::string g_CharacterHandsTableMount;	//GetArchivesMountKey() when the table was read.

bool IsCharacterHandsTableLoaded()
{
	return g_bCharacterHandsTableLoaded && g_CharacterHandsTableMount == GetArchivesMountKey();
}

/**
*	The table is shared by all models (not per model). Order: data/csomv/character_hands.json (made by
*	tools/gen_skin_configs.py or by hand; it hides newer game tables while it is there), then the game's own tables
*	(gfx/tattoo/tattoo.cso, Item.csv, cso_<language>.txt), each file looked up in data/, data/<archive root>/, then the
*	archives of the mounted install.
*/
void LoadCharacterHandsTable()
{
	g_CharacterHandsTable = {};
	g_CharacterHandsTableMount = GetArchivesMountKey();
	g_bCharacterHandsTableLoaded = true;

	std::string fileName;

	{
		std::error_code error;

		if( const auto json = filesystem::GetCsomvDataDir() / "character_hands.json"; std::filesystem::is_regular_file( json, error ) )
			fileName = json.u8string();
	}

	if( fileName.empty() )
	{
		auto& archives = filesystem::CGameArchives::Instance();

		if( cso::LoadCharacterHandsTable( archives.GetArchives(), g_CharacterHandsTable ) )
		{
			Message( "Loaded character hands from the %s (%u hand textures, %u characters and tattoos)\n",
				g_CharacterHandsTable.file.c_str(), static_cast<unsigned int>( g_CharacterHandsTable.types.size() ),
				static_cast<unsigned int>( g_CharacterHandsTable.entries.size() ) );
		}
		else
			g_CharacterHandsTable = {};

		return;
	}

	util::JsonValue root;

	if( !ReadJsonFile( fileName, root ) )
		return;

	auto& table = g_CharacterHandsTable;

	if( root.HasKey( "handTextures" ) && root.Get( "handTextures" ).IsArray() )
	{
		for( const auto& item : root.Get( "handTextures" ).AsArray() )
		{
			if( !item.IsObject() )
				continue;

			CStudioModelEntity::HandTextureType type;

			type.type = item.GetString( "type" );
			type.file = item.GetString( "file" );
			type.texture = ToLower( item.GetString( "texture" ) );
			type.iMatchHeight = item.GetInt( "matchHeight" );
			type.iWidth = item.GetInt( "width" );
			type.iHeight = item.GetInt( "height" );

			if( item.HasKey( "offset" ) && item.Get( "offset" ).IsArray() && item.Get( "offset" ).AsArray().size() >= 2 )
			{
				type.iOffsetX = item.Get( "offset" ).AsArray()[ 0 ].AsInt();
				type.iOffsetY = item.Get( "offset" ).AsArray()[ 1 ].AsInt();
			}

			if( !type.file.empty() && !type.texture.empty() )
				table.types.push_back( std::move( type ) );
		}
	}

	for( const char* pszKey : { "characters", "tattoos" } )
	{
		if( !root.HasKey( pszKey ) || !root.Get( pszKey ).IsArray() )
			continue;

		for( const auto& item : root.Get( pszKey ).AsArray() )
		{
			if( !item.IsObject() )
				continue;

			CStudioModelEntity::CharacterHands entry;

			entry.iId = item.GetInt( "id" );
			entry.resource = item.GetString( "resource" );
			entry.name = item.GetString( "name" );
			entry.title = item.GetString( "title" );
			entry.bTattooAble = item.GetBool( "tattooAble" );

			if( item.HasKey( "files" ) && item.Get( "files" ).IsArray() )
			{
				for( const auto& file : item.Get( "files" ).AsArray() )
				{
					if( file.IsString() )
						entry.files.push_back( file.AsString() );
				}
			}

			if( !entry.resource.empty() )
				table.entries.push_back( std::move( entry ) );
		}
	}

	table.file = fileName;
	g_bCharacterHandsTableLoaded = true;

	Message( "Loaded character hands from '%s' (%u hand textures, %u characters and tattoos)\n", fileName.c_str(),
		static_cast<unsigned int>( table.types.size() ), static_cast<unsigned int>( table.entries.size() ) );
}

/**
*	A weapon paint image, looked up like any game file: its file name next to the model, data/, data/<archive root>/,
*	then the archives.
*/
std::string FindWeaponPaintFile( const std::string& modelFileName, const std::string& file )
{
	return studiomdl::ResolveGameFile( modelFileName, file );
}

std::filesystem::path WeaponPaintFileName( const std::string& modelFileName )
{
	return std::filesystem::u8path( std::filesystem::u8path( modelFileName ).stem().u8string() + ".weaponpaint.json" );
}

/**
*	Where a model's weapon paint json goes: next to the model, or data/csomv/weaponpaints/ for a model opened from the
*	archives (next to it is the archive cache).
*/
std::string DefaultWeaponPaintFile( const std::string& modelFileName )
{
	if( filesystem::IsOpenedFromArchives( modelFileName ) )
		return ( filesystem::GetCsomvDataDir() / "weaponpaints" / WeaponPaintFileName( modelFileName ) ).u8string();

	return ( std::filesystem::u8path( modelFileName ).parent_path() / WeaponPaintFileName( modelFileName ) ).u8string();
}

cso::WeaponPaintTable g_WeaponPaintTable;
std::string g_WeaponPaintTableMount;	//GetArchivesMountKey() when the table was read.
bool g_bWeaponPaintTableLoaded = false;

/**
*	The weapon paint table of the mounted CSO install, read once per mount (or again when bReload is set).
*/
const cso::WeaponPaintTable& GetWeaponPaintTable( const bool bReload )
{
	const std::string mount = GetArchivesMountKey();

	if( bReload || !g_bWeaponPaintTableLoaded || g_WeaponPaintTableMount != mount )
	{
		g_WeaponPaintTable = {};
		g_WeaponPaintTableMount = mount;
		g_bWeaponPaintTableLoaded = true;

		//Each table file from data/, data/<archive root>/, then the archives of the mounted install.
		auto& archives = filesystem::CGameArchives::Instance();

		if( cso::LoadWeaponPaintTable( archives.GetArchives(), g_WeaponPaintTable ) )
		{
			Message( "Loaded weapon paints from the %s (%u models)\n", g_WeaponPaintTable.file.c_str(),
				static_cast<unsigned int>( g_WeaponPaintTable.models.size() ) );
		}
		else
			g_WeaponPaintTable = {};
	}

	return g_WeaponPaintTable;
}

cso::WeaponDataTable g_WeaponDataTable;
std::string g_WeaponDataTableMount;	//GetArchivesMountKey() when the table was read.
bool g_bWeaponDataTableLoaded = false;

/**
*	The weapons/*.json records of the mounted CSO install and the skin models hw.dll derives from them, read once per
*	mount (or again when bReload is set).
*/
const cso::WeaponDataTable& GetWeaponDataTable( const bool bReload )
{
	const std::string mount = GetArchivesMountKey();

	if( bReload || !g_bWeaponDataTableLoaded || g_WeaponDataTableMount != mount )
	{
		g_WeaponDataTable = {};
		g_WeaponDataTableMount = mount;
		g_bWeaponDataTableLoaded = true;

		const auto& archives = filesystem::CGameArchives::Instance().GetArchives();

		//The ids hw.dll's loader keeps: scanned from the install's Bin/hw.dll (read only) with the signatures of
		//data/csomv/engine_weapondata.json, else its fallback ranges.
		std::string hwDll;

		if( archives.IsMounted() && !archives.Root().empty() )
			hwDll = ( std::filesystem::u8path( archives.Root() ) / "Bin" / "hw.dll" ).u8string();

		const auto filter = cso::LoadWeaponIdFilter( ( filesystem::GetCsomvDataDir() / "engine_weapondata.json" ).u8string(), hwDll );

		if( !filter.warning.empty() )
			Warning( "%s\n", filter.warning.c_str() );

		if( cso::LoadWeaponDataTable( archives, filter, g_WeaponDataTable ) )
		{
			Message( "Loaded weapon data from the %s, %u run-time skin models; weapon ids: %s\n", g_WeaponDataTable.file.c_str(),
				static_cast<unsigned int>( g_WeaponDataTable.skinModels.size() ), filter.source.c_str() );
		}
		else
			g_WeaponDataTable = {};
	}

	return g_WeaponDataTable;
}

std::unordered_set<std::string> g_StaticSkinModels;
bool g_bStaticSkinModelsLoaded = false;

/**
*	The skin model names (lowercase) of every engine data file in data/csomv/engines/: hw.dll's static table
*	(sub_1800BD130). sub_180550D40 appends the weapon data's skin models after it and a duplicated name keeps the static
*	entry (e.g. v_automagw: models/high/v_deagle_automagv.mdl, not v_automag.mdl), whichever model it was written for.
*/
const std::unordered_set<std::string>& GetStaticSkinModels()
{
	if( !g_bStaticSkinModelsLoaded )
	{
		g_bStaticSkinModelsLoaded = true;

		std::error_code error;

		for( std::filesystem::directory_iterator it( filesystem::GetCsomvDataDir() / "engines", error ), end; !error && it != end; it.increment( error ) )
		{
			const std::string fileName = it->path().filename().u8string();

			if( fileName.size() <= 12 || ToLower( fileName.substr( fileName.size() - 12 ) ) != ".engine.json" )
				continue;

			util::JsonValue root;

			if( !modeldata::ReadFile( it->path().u8string(), modeldata::Type::Hw, root ) || !root.Get( "models" ).IsObject() )
				continue;

			for( const auto& [ path, entry ] : root.Get( "models" ).AsObject() )
			{
				if( entry.HasKey( "basePath" ) )
					g_StaticSkinModels.insert( ToLower( path ) );
			}
		}
	}

	return g_StaticSkinModels;
}

const cso::WeaponItemTable& GetWeaponItemTable( bool bReload );

/**
*	A choice of the built-in "gameId" variable, named from Item.csv.
*/
CStudioModelEntity::ClientVariable::Choice MakeWeaponIdValue( const int iId )
{
	CStudioModelEntity::ClientVariable::Choice choice;
	choice.value.flNumber = iId;

	if( const auto pItem = GetWeaponItemTable( false ).Find( iId ) )
		choice.name = pItem->title.empty() || pItem->title == pItem->name ? pItem->name : pItem->name + " - " + pItem->title;

	return choice;
}

cso::WeaponItemTable g_WeaponItemTable;
std::string g_WeaponItemTableMount;	//GetArchivesMountKey() when the table was read.
bool g_bWeaponItemTableLoaded = false;

/**
*	The weapons of the mounted CSO install's Item.csv (InGameID -> name, title), read once per mount (or again when
*	bReload is set).
*/
const cso::WeaponItemTable& GetWeaponItemTable( const bool bReload )
{
	const std::string mount = GetArchivesMountKey();

	if( bReload || !g_bWeaponItemTableLoaded || g_WeaponItemTableMount != mount )
	{
		g_WeaponItemTable = {};
		g_WeaponItemTableMount = mount;
		g_bWeaponItemTableLoaded = true;

		if( cso::LoadWeaponItemTable( filesystem::CGameArchives::Instance().GetArchives(), g_WeaponItemTable ) )
		{
			Message( "Loaded weapon names from the %s (%u weapon ids)\n", g_WeaponItemTable.file.c_str(),
				static_cast<unsigned int>( g_WeaponItemTable.byInGameId.size() ) );
		}
		else
			g_WeaponItemTable = {};
	}

	return g_WeaponItemTable;
}

cso::WeaponPaintItemTable g_WeaponPaintItemTable;
std::string g_WeaponPaintItemTableMount;	//GetArchivesMountKey() when the table was read.
bool g_bWeaponPaintItemTableLoaded = false;

/**
*	data/csomv/metadata/WeaponPaints.json: the weapon paint lists the game server sends (hw.dll Packet_Metadata slot 2
*	sub_180C489F0, metadata index 6: per weapon item number its paint item numbers; it clears WeaponPaintItemTable and
*	fills it again, so it replaces WeaponPaint_ItemID.csv). Layout: { "Version": 1, "<weapon item number>": { "Paints":
*	[ <paint item number>, ... ] }, ... }.
*	@return Whether the file was found and read.
*/
static bool LoadWeaponPaintMetadata( cso::WeaponPaintItemTable& table )
{
	table = {};

	std::error_code error;

	const auto path = filesystem::GetCsomvDataDir() / "metadata" / "WeaponPaints.json";

	if( !std::filesystem::is_regular_file( path, error ) )
		return false;

	const std::string fileName = path.u8string();

	util::JsonValue root;

	if( !ReadJsonFile( fileName, root ) )
		return false;

	if( const int iVersion = root.GetInt( "Version", 0 ); iVersion != 1 )
	{
		Warning( "'%s': version %d is not supported (1 is), the file is not used\n", fileName.c_str(), iVersion );
		return false;
	}

	for( const auto& [ key, value ] : root.AsObject() )
	{
		if( key.empty() || !std::all_of( key.begin(), key.end(), []( const char c ) { return c >= '0' && c <= '9'; } ) )
			continue;

		if( !value.IsObject() || !value.HasKey( "Paints" ) || !value.Get( "Paints" ).IsArray() )
			continue;

		auto& paints = table.paintsByItemId[ std::stoi( key ) ];

		for( const auto& paint : value.Get( "Paints" ).AsArray() )
		{
			if( !paint.IsNumber() )
				continue;

			const int iPaint = paint.AsInt();
			paints.push_back( iPaint );
			table.listedPaints.insert( iPaint );
		}
	}

	if( table.paintsByItemId.empty() )
	{
		Warning( "'%s': no weapon paint lists, the file is not used\n", fileName.c_str() );
		table = {};
		return false;
	}

	table.file = "server metadata: " + fileName;

	return true;
}

/**
*	The weapons' paint lists: data/csomv/metadata/WeaponPaints.json (the server's lists) if present, else the mounted
*	CSO install's WeaponPaint_ItemID.csv (weapon item number -> its generic paints), read once per mount (or again when
*	bReload is set).
*/
const cso::WeaponPaintItemTable& GetWeaponPaintItemTable( const bool bReload )
{
	const std::string mount = GetArchivesMountKey();

	if( bReload || !g_bWeaponPaintItemTableLoaded || g_WeaponPaintItemTableMount != mount )
	{
		g_WeaponPaintItemTable = {};
		g_WeaponPaintItemTableMount = mount;
		g_bWeaponPaintItemTableLoaded = true;

		if( LoadWeaponPaintMetadata( g_WeaponPaintItemTable )
			|| cso::LoadWeaponPaintItemTable( filesystem::CGameArchives::Instance().GetArchives(), g_WeaponPaintItemTable ) )
		{
			Message( "Loaded the weapons' paint lists from the %s (%u weapons, %u paints)\n", g_WeaponPaintItemTable.file.c_str(),
				static_cast<unsigned int>( g_WeaponPaintItemTable.paintsByItemId.size() ),
				static_cast<unsigned int>( g_WeaponPaintItemTable.listedPaints.size() ) );
		}
		else
			g_WeaponPaintItemTable = {};
	}

	return g_WeaponPaintItemTable;
}

/**
*	Order, first found wins: <model file stem>.weaponpaint.json next to the model (not for a model opened from the
*	archives), data/csomv/weaponpaints/<model file stem>.weaponpaint.json (also where tools/gen_skin_configs.py writes),
*	then the game's resource/WeaponPaint/WeaponPaint_Texture.csv (with Item.csv and cso_<language>.txt).
*	@return Whether paints were read; sourceFile is where.
*/
bool ReadWeaponPaints( const std::string& modelFileName, std::vector<CStudioModelEntity::WeaponPaint>& paints, std::string& sourceFile )
{
	paints.clear();
	sourceFile.clear();

	const std::string stem = std::filesystem::u8path( modelFileName ).stem().u8string();
	const auto fileName = WeaponPaintFileName( modelFileName );

	std::error_code error;

	std::string file;

	if( !filesystem::IsOpenedFromArchives( modelFileName ) )
	{
		if( const auto local = std::filesystem::u8path( modelFileName ).parent_path() / fileName; std::filesystem::is_regular_file( local, error ) )
			file = local.u8string();
	}

	if( file.empty() )
	{
		if( const auto shared = filesystem::GetCsomvDataDir() / "weaponpaints" / fileName; std::filesystem::is_regular_file( shared, error ) )
			file = shared.u8string();
	}

	if( file.empty() )
	{
		const auto& table = GetWeaponPaintTable( false );

		if( const auto pModelPaints = table.Find( modelFileName ) )
		{
			for( const auto& modelPaint : *pModelPaints )
			{
				CStudioModelEntity::WeaponPaint paint;

				paint.iId = modelPaint.iId;
				paint.name = modelPaint.name;
				paint.title = modelPaint.title;

				for( const auto& texture : modelPaint.textures )
				{
					CStudioModelEntity::WeaponPaintTexture paintTexture;

					paintTexture.iIndex = texture.iIndex;
					paintTexture.file = texture.file;

					if( paintTexture.iIndex >= 0 && !paintTexture.file.empty() )
						paint.textures.push_back( std::move( paintTexture ) );
				}

				if( paint.iId != 0 && !paint.textures.empty() )
					paints.push_back( std::move( paint ) );
			}

			if( !paints.empty() )
			{
				sourceFile = table.file;

				Message( "Loaded %u weapon paints of '%s' from the %s\n", static_cast<unsigned int>( paints.size() ), stem.c_str(), table.file.c_str() );

				return true;
			}
		}

		return false;
	}

	util::JsonValue root;

	if( !ReadJsonFile( file, root ) )
		return false;

	if( !root.HasKey( "paints" ) || !root.Get( "paints" ).IsArray() )
		return false;

	for( const auto& item : root.Get( "paints" ).AsArray() )
	{
		if( !item.IsObject() )
			continue;

		CStudioModelEntity::WeaponPaint paint;

		paint.iId = item.GetInt( "id" );
		paint.name = item.GetString( "name" );
		paint.title = item.GetString( "title" );

		if( item.HasKey( "textures" ) && item.Get( "textures" ).IsArray() )
		{
			for( const auto& texture : item.Get( "textures" ).AsArray() )
			{
				if( !texture.IsObject() )
					continue;

				CStudioModelEntity::WeaponPaintTexture paintTexture;

				paintTexture.iIndex = texture.GetInt( "index", -1 );
				paintTexture.file = texture.GetString( "file" );

				if( paintTexture.iIndex >= 0 && !paintTexture.file.empty() )
					paint.textures.push_back( std::move( paintTexture ) );
			}
		}

		if( paint.iId != 0 && !paint.textures.empty() )
			paints.push_back( std::move( paint ) );
	}

	sourceFile = file;

	Message( "Loaded %u weapon paints from '%s'\n", static_cast<unsigned int>( paints.size() ), file.c_str() );

	return true;
}

/**
*	Puts paint iId of paints into overrides (sized to the model's textures); the textures and cube maps it creates are
*	added to textures and cubeTextures.
*/
/**
*	Loads image file fileName as the replacement of texture iIndex of model (overrides sized to the model's textures).
*	name is the game's name of the image: "$" in it sets the texture state, its "@NN" token the environment map.
*	The texture and cube map it creates are added to textures and cubeTextures; cubes shares cube maps by token id.
*/
bool LoadOverrideImage( const studiomdl::CStudioModel& model, const int iIndex, const std::string& fileName, const std::string& name,
	std::vector<studiomdl::TextureOverride>& overrides, std::vector<GLuint>& textures, std::vector<GLuint>& cubeTextures,
	std::vector<std::pair<int, GLuint>>& cubes, int& iWidth, int& iHeight )
{
	const std::string& modelFileName = model.GetFileName();
	const mstudiotexture_t* const pTextures = model.GetTextureHeader()->GetTextures();

	std::vector<uint8_t> rgba;

	if( !studiomdl::LoadTextureImageFile( fileName, iWidth, iHeight, rgba ) )
		return false;

	//TGA images keep their alpha (the "$xa" ones blend with it); BMPs have none.
	const bool bKeepAlpha = ToLower( std::filesystem::u8path( fileName ).extension().u8string() ) == ".tga";

	const GLuint textureId = studiomdl::CreateTextureFromRGBA( rgba, iWidth, iHeight, pTextures[ iIndex ].flags, bKeepAlpha );

	if( textureId == 0 )
		return false;

	textures.push_back( textureId );

	auto& textureOverride = overrides[ static_cast<size_t>( iIndex ) ];

	textureOverride.textureId = textureId;

	//"$" anywhere in the name: its state replaces the model texture's (sub_1806FBE00).
	const studiomdl::TextureNameState nameState = studiomdl::CStudioModelConfig::DecodeTextureNameAnywhere( name.c_str() );

	textureOverride.bNameState = nameState.bPrefixed;
	textureOverride.nameState = nameState.bPrefixed ? nameState : studiomdl::TextureNameState{};

	//The environment map belongs to the image: its "@NN" token, or none.
	textureOverride.bEnvMap = true;
	textureOverride.envCubeTexture = 0;

	if( const int tokenId = studiomdl::GetEnvMapTokenIdAnywhere( name.c_str() ); tokenId >= 0 )
	{
		auto cube = std::find_if( cubes.begin(), cubes.end(), [ = ]( const auto& entry ) { return entry.first == tokenId; } );

		if( cube == cubes.end() )
		{
			GLuint cubeTexture = 0;
			studiomdl::EnvMapMaterial material;

			if( studiomdl::LoadEnvMapMaterial( modelFileName, tokenId, material ) )
			{
				cubeTexture = studiomdl::LoadEnvCubeMap( modelFileName, material.cubeName );

				if( cubeTexture != 0 )
					cubeTextures.push_back( cubeTexture );
			}

			cube = cubes.emplace( cubes.end(), tokenId, cubeTexture );
		}

		textureOverride.envCubeTexture = cube->second;
	}

	return true;
}

/**
*	The game's model json of an alias (skin) model, models/<alias stem>.json: its "bindTex" entries ({ "texIndex": 1, "texName":
*	"$20@004x_02_v.bmp" }) replace texture texIndex with the image models/texture/<texName>. The engine loads an alias such as
*	v_alterationammogunex.mdl from the base model's file (no texture prefix), so the renamed textures only come from this json.
*/
void ApplyAliasBindTex( const studiomdl::CStudioModel& model, const std::string& aliasStem,
	std::vector<studiomdl::TextureOverride>& overrides, std::vector<GLuint>& textures, std::vector<GLuint>& cubeTextures )
{
	const std::string& modelFileName = model.GetFileName();
	const studiohdr_t* const pTexHdr = model.GetTextureHeader();

	if( !pTexHdr || pTexHdr->numtextures <= 0 || aliasStem.empty() )
		return;

	const std::string jsonFile = studiomdl::ResolveGameFile( modelFileName, "models/" + aliasStem + ".json" );

	util::JsonValue root;

	if( jsonFile.empty() || !ReadJsonFile( jsonFile, root ) || !root.HasKey( "bindTex" ) || !root.Get( "bindTex" ).IsArray() )
		return;

	if( overrides.size() < static_cast<size_t>( pTexHdr->numtextures ) )
		overrides.resize( static_cast<size_t>( pTexHdr->numtextures ) );

	std::vector<std::pair<int, GLuint>> cubes;

	for( const auto& item : root.Get( "bindTex" ).AsArray() )
	{
		if( !item.IsObject() || !item.HasKey( "texIndex" ) || !item.HasKey( "texName" ) )
			continue;

		const int iIndex = item.GetInt( "texIndex", -1 );
		const std::string name = item.GetString( "texName" );

		if( iIndex < 0 || iIndex >= pTexHdr->numtextures || name.empty() )
			continue;

		const std::string fileName = studiomdl::ResolveGameFile( modelFileName, "models/texture/" + name );

		int iWidth = 0, iHeight = 0;

		if( !fileName.empty() && LoadOverrideImage( model, iIndex, fileName, name, overrides, textures, cubeTextures, cubes, iWidth, iHeight ) )
			Message( "Alias model %s: texture %d -> \"%s\" (%dx%d)\n", aliasStem.c_str(), iIndex, fileName.c_str(), iWidth, iHeight );
		else
			Warning( "Alias model %s: bindTex texture %d \"%s\" not found\n", aliasStem.c_str(), iIndex, name.c_str() );
	}
}

void BuildWeaponPaintOverrides( const studiomdl::CStudioModel& model, std::vector<CStudioModelEntity::WeaponPaint>& paints, const int iId,
	std::vector<studiomdl::TextureOverride>& overrides, std::vector<GLuint>& textures, std::vector<GLuint>& cubeTextures )
{
	for( auto& paint : paints )
	{
		for( auto& texture : paint.textures )
			texture.resolved.clear();
	}

	if( iId == 0 )
		return;

	auto it = std::find_if( paints.begin(), paints.end(), [ = ]( const CStudioModelEntity::WeaponPaint& paint ) { return paint.iId == iId; } );

	if( it == paints.end() )
		return;

	const std::string& modelFileName = model.GetFileName();
	const studiohdr_t* const pTexHdr = model.GetTextureHeader();

	if( !pTexHdr || pTexHdr->numtextures <= 0 )
		return;

	const mstudiotexture_t* const pTextures = pTexHdr->GetTextures();

	if( overrides.size() < static_cast<size_t>( pTexHdr->numtextures ) )
		overrides.resize( static_cast<size_t>( pTexHdr->numtextures ) );

	const std::string modelName = std::filesystem::u8path( modelFileName ).filename().u8string();

	//Token id -> cube map, so textures of one paint sharing a token share the cube map.
	std::vector<std::pair<int, GLuint>> cubes;

	for( auto& texture : it->textures )
	{
		if( texture.iIndex < 0 || texture.iIndex >= pTexHdr->numtextures )
		{
			Warning( "Weapon paint %d (%s): texture %d is not in the model (%d textures)\n", it->iId, modelName.c_str(), texture.iIndex, pTexHdr->numtextures );
			continue;
		}

		const std::string fileName = FindWeaponPaintFile( modelFileName, texture.file );

		if( fileName.empty() )
		{
			Warning( "Weapon paint %d (%s): \"%s\" not found\n", it->iId, modelName.c_str(), texture.file.c_str() );
			continue;
		}

		int iWidth = 0, iHeight = 0;

		if( !LoadOverrideImage( model, texture.iIndex, fileName, texture.file, overrides, textures, cubeTextures, cubes, iWidth, iHeight ) )
		{
			Warning( "Weapon paint %d (%s): could not load \"%s\"\n", it->iId, modelName.c_str(), fileName.c_str() );
			continue;
		}

		texture.resolved = fileName;

		Message( "Weapon paint %d: %s texture %d \"%s\" -> \"%s\" (%dx%d)\n", it->iId, modelName.c_str(), texture.iIndex, pTextures[ texture.iIndex ].name, fileName.c_str(), iWidth, iHeight );
	}
}

bool HasAnyOverride( const std::vector<studiomdl::TextureOverride>& overrides )
{
	return std::any_of( overrides.begin(), overrides.end(),
		[]( const studiomdl::TextureOverride& o ) { return o.textureId != 0 || o.bNameState || o.bEnvMap || o.uvWidth > 0; } );
}
}

std::string CStudioModelEntity::GetDefaultWeaponPaintFile() const
{
	if( !m_pModel )
		return {};

	return DefaultWeaponPaintFile( m_pModel->GetFileName() );
}

void CStudioModelEntity::LoadWeaponPaintConfig()
{
	m_WeaponPaints.clear();
	m_WeaponPaintFile.clear();
	m_WeaponPaintFilter.clear();
	m_iWeaponPaint = 0;

	if( !m_pModel )
		return;

	const std::string& modelFileName = m_pModel->GetFileName();
	const auto modelDir = std::filesystem::u8path( modelFileName ).parent_path();

	//hw.dll sub_1806FB640 keys the paints by the loaded model's file name, then by the name in the model's header. A skin
	//model is loaded under its own name: its paints, else the header's name (the base model's).
	if( m_iEngineSkinModel >= 0 && static_cast<size_t>( m_iEngineSkinModel ) < m_EngineSkinModels.size() )
	{
		const std::string skinName = std::filesystem::u8path( m_EngineSkinModels[ static_cast<size_t>( m_iEngineSkinModel ) ].model ).filename().u8string();

		if( ReadWeaponPaints( ( modelDir / std::filesystem::u8path( skinName ) ).u8string(), m_WeaponPaints, m_WeaponPaintFile ) )
			m_WeaponPaintFilter = "Skin " + skinName + "'s own paints.";
		else
		{
			const std::string headerName = std::filesystem::u8path( m_pModel->GetStudioHeader()->name ).filename().u8string();

			ReadWeaponPaints( ( modelDir / std::filesystem::u8path( headerName ) ).u8string(), m_WeaponPaints, m_WeaponPaintFile );
			m_WeaponPaintFilter = "Skin " + skinName + ": no own paints, " + headerName + "'s.";
		}
	}
	else if( !ReadWeaponPaints( modelFileName, m_WeaponPaints, m_WeaponPaintFile ) )
	{
		//No paints under the file name: the header's name when it differs (a renamed or copied model).
		const std::string headerName = std::filesystem::u8path( m_pModel->GetStudioHeader()->name ).filename().u8string();
		const std::string fileName = std::filesystem::u8path( modelFileName ).filename().u8string();

		if( !headerName.empty() && ToLower( headerName ) != ToLower( fileName )
			&& ReadWeaponPaints( ( modelDir / std::filesystem::u8path( headerName ) ).u8string(), m_WeaponPaints, m_WeaponPaintFile ) )
			m_WeaponPaintFilter = "No paints for " + fileName + ": those of the model header's name " + headerName + ".";
	}

	if( m_WeaponPaints.empty() )
		return;

	//The selected weapon id takes a listed paint (data/csomv/metadata/WeaponPaints.json, else WeaponPaint_ItemID.csv) only
	//if its own row lists it. With the item id mapping ignored the paints stay, the line under the list counts them.
	if( const int iWeaponId = GetSelectedWeaponId(); iWeaponId > 0 )
	{
		const auto& paintItems = GetWeaponPaintItemTable( false );

		if( !paintItems.paintsByItemId.empty() )
		{
			static const std::vector<int> NO_ITEMS;

			const auto pItem = GetWeaponItemTable( false ).Find( iWeaponId );
			const auto& itemIds = pItem ? pItem->itemIds : NO_ITEMS;

			const auto notAllowed = [ & ]( const WeaponPaint& paint )
			{
				return paintItems.IsListed( paint.iId ) && !paintItems.Allows( itemIds, paint.iId );
			};

			size_t removed = 0;

			if( g_bIgnoreWeaponPaintItems )
				removed = static_cast<size_t>( std::count_if( m_WeaponPaints.begin(), m_WeaponPaints.end(), notAllowed ) );
			else
			{
				const auto oldSize = m_WeaponPaints.size();
				m_WeaponPaints.erase( std::remove_if( m_WeaponPaints.begin(), m_WeaponPaints.end(), notAllowed ), m_WeaponPaints.end() );
				removed = oldSize - m_WeaponPaints.size();
			}

			if( removed > 0 )
			{
				if( !m_WeaponPaintFilter.empty() )
					m_WeaponPaintFilter += " ";

				const bool bMetadata = paintItems.file.rfind( "server metadata", 0 ) == 0;

				m_WeaponPaintFilter += std::to_string( removed ) + " paint(s) not listed for weapon " + std::to_string( iWeaponId )
					+ ( bMetadata ? " (server metadata WeaponPaints.json)" : " (WeaponPaint_ItemID.csv)" )
					+ ( g_bIgnoreWeaponPaintItems ? ", shown: item id mapping ignored." : "." );
			}
		}
	}

	//Keep the paint the user picked last if this model has it too.
	if( g_iLastWeaponPaint != 0 )
	{
		if( std::any_of( m_WeaponPaints.begin(), m_WeaponPaints.end(), []( const WeaponPaint& paint ) { return paint.iId == g_iLastWeaponPaint; } ) )
			m_iWeaponPaint = g_iLastWeaponPaint;
	}
}

void CStudioModelEntity::ReloadWeaponPaintConfig()
{
	const int iPaint = m_iWeaponPaint;

	//Read the install's table again too.
	GetWeaponPaintTable( true );
	GetWeaponItemTable( true );
	GetWeaponPaintItemTable( true );

	LoadWeaponPaintConfig();

	for( auto& part : m_ViewModelParts )
		LoadViewModelPartPaintConfig( part );

	if( std::any_of( m_WeaponPaints.begin(), m_WeaponPaints.end(), [ = ]( const WeaponPaint& paint ) { return paint.iId == iPaint; } ) )
		m_iWeaponPaint = iPaint;

	RebuildTextureOverrides();
}

std::string CStudioModelEntity::GetVariantPath() const
{
	return m_iEngineSkinModel >= 0 && static_cast<size_t>( m_iEngineSkinModel ) < m_EngineSkinModels.size()
		? m_EngineSkinModels[ static_cast<size_t>( m_iEngineSkinModel ) ].model : std::string();
}

void CStudioModelEntity::UpdateGameIdVariable()
{
	m_ClientVariables.erase( std::remove_if( m_ClientVariables.begin(), m_ClientVariables.end(), []( const ClientVariable& variable )
		{ return variable.name == "gameId" && variable.model.empty(); } ), m_ClientVariables.end() );

	const std::vector<int> ids = GetVariantPath().empty() ? GetBaseGameIds() : m_EngineSkinModels[ static_cast<size_t>( m_iEngineSkinModel ) ].weaponIds;

	if( ids.empty() )
		return;

	ClientVariable variable;
	variable.name = "gameId";
	variable.note = "The weapon using this model (\"gameId\" of the client, server and engine data, then the game's weapons/*.json; "
		"Item.csv InGameID). Events and effects may test it in \"when\".";

	for( const int iId : ids )
		variable.values.push_back( MakeWeaponIdValue( iId ) );

	m_ClientVariables.insert( m_ClientVariables.begin(), std::move( variable ) );
}

std::vector<int> CStudioModelEntity::GetBaseGameIds() const
{
	std::vector<int> ids;

	if( !m_pModel )
		return ids;

	for( const auto pData : { &m_ClientData, &m_ServerData, &m_EngineData } )
		modeldata::AddToSet( modeldata::GetEntry( *pData, m_pModel->GetFileName(), {} ), "gameId", ids );

	const std::string stem = ToLower( std::filesystem::u8path( m_pModel->GetFileName() ).stem().u8string() );

	//The records are sorted by InGameID.
	for( const auto& weapon : GetWeaponDataTable( false ).weapons )
	{
		for( const auto& model : weapon.models )
		{
			if( ToLower( std::filesystem::u8path( model ).stem().u8string() ) == stem )
			{
				if( std::find( ids.begin(), ids.end(), weapon.iInGameId ) == ids.end() )
					ids.push_back( weapon.iInGameId );

				break;
			}
		}
	}

	return ids;
}

void CStudioModelEntity::SetWeaponPaint( int iId )
{
	m_iWeaponPaint = iId;
	g_iLastWeaponPaint = iId;

	RebuildTextureOverrides();
}

const CStudioModelEntity::CharacterHandsTable& CStudioModelEntity::GetCharacterHandsTable()
{
	if( !IsCharacterHandsTableLoaded() )
		LoadCharacterHandsTable();

	return g_CharacterHandsTable;
}

void CStudioModelEntity::ReloadCharacterHandsTable()
{
	LoadCharacterHandsTable();
	RebuildTextureOverrides();
}

const std::string& CStudioModelEntity::GetCharacterHands()
{
	return g_CharacterHands;
}

void CStudioModelEntity::SetCharacterHands( const std::string& resource )
{
	g_CharacterHands = resource;

	RebuildTextureOverrides();
}

void CStudioModelEntity::FreeTextureOverrides()
{
	if( !m_OverrideTextures.empty() )
		glDeleteTextures( static_cast<GLsizei>( m_OverrideTextures.size() ), m_OverrideTextures.data() );

	if( !m_OverrideCubeTextures.empty() )
		glDeleteTextures( static_cast<GLsizei>( m_OverrideCubeTextures.size() ), m_OverrideCubeTextures.data() );

	m_OverrideTextures.clear();
	m_OverrideCubeTextures.clear();
	m_TextureOverrides.clear();
	m_HandMatches.clear();
}

void CStudioModelEntity::RebuildTextureOverrides()
{
	FreeTextureOverrides();

	//View model parts get the same paint from their own tables (and are cleared when there is no model).
	for( auto& part : m_ViewModelParts )
		RebuildViewModelPartOverrides( part );

	if( !m_pModel )
		return;

	if( !IsCharacterHandsTableLoaded() )
		LoadCharacterHandsTable();

	const studiohdr_t* const pTexHdr = m_pModel->GetTextureHeader();

	if( !pTexHdr || pTexHdr->numtextures <= 0 )
		return;

	m_TextureOverrides.resize( static_cast<size_t>( pTexHdr->numtextures ) );

	//The skin model renames the model's textures when the game loads it (sub_18096B610), so paint and hands draw over it.
	ApplyEngineSkinModel();

	//StudioSetupSkin tries the hand textures before the weapon paint (sub_180B7E400, then sub_180553310), so hands win.
	ApplyWeaponPaint();
	ApplyCharacterHands();
	ApplyEnvMapPreviews();

	if( !HasAnyOverride( m_TextureOverrides ) )
		m_TextureOverrides.clear();
}

int CStudioModelEntity::GetEnvMapPreview( int iTexture ) const
{
	if( iTexture < 0 || static_cast<size_t>( iTexture ) >= m_EnvMapPreviews.size() )
		return ENVMAP_PREVIEW_OFF;

	return m_EnvMapPreviews[ static_cast<size_t>( iTexture ) ];
}

void CStudioModelEntity::SetEnvMapPreview( int iTexture, int iTokenId )
{
	const studiohdr_t* const pTexHdr = m_pModel ? m_pModel->GetTextureHeader() : nullptr;

	if( !pTexHdr || iTexture < 0 || iTexture >= pTexHdr->numtextures )
		return;

	if( m_EnvMapPreviews.size() < static_cast<size_t>( pTexHdr->numtextures ) )
		m_EnvMapPreviews.resize( static_cast<size_t>( pTexHdr->numtextures ), ENVMAP_PREVIEW_OFF );

	m_EnvMapPreviews[ static_cast<size_t>( iTexture ) ] = iTokenId;

	RebuildTextureOverrides();
}

void CStudioModelEntity::ApplyEnvMapPreviews()
{
	const std::string& modelFileName = m_pModel->GetFileName();

	//Token id -> cube map, shared by the textures previewing the same one.
	std::vector<std::pair<int, GLuint>> cubes;

	for( size_t i = 0; i < m_EnvMapPreviews.size() && i < m_TextureOverrides.size(); ++i )
	{
		const int tokenId = m_EnvMapPreviews[ i ];

		if( tokenId == ENVMAP_PREVIEW_OFF )
			continue;

		auto& textureOverride = m_TextureOverrides[ i ];

		textureOverride.bEnvMap = true;
		textureOverride.envCubeTexture = 0;

		if( tokenId < 0 )
			continue;

		auto cube = std::find_if( cubes.begin(), cubes.end(), [ = ]( const auto& entry ) { return entry.first == tokenId; } );

		if( cube == cubes.end() )
		{
			GLuint cubeTexture = 0;
			studiomdl::EnvMapMaterial material;

			if( studiomdl::LoadEnvMapMaterial( modelFileName, tokenId, material ) )
			{
				cubeTexture = studiomdl::LoadEnvCubeMap( modelFileName, material.cubeName );

				if( cubeTexture != 0 )
					m_OverrideCubeTextures.push_back( cubeTexture );
			}

			if( cubeTexture == 0 )
				Warning( "Environment map preview: @%03d could not be loaded\n", tokenId );

			cube = cubes.emplace( cubes.end(), tokenId, cubeTexture );
		}

		textureOverride.envCubeTexture = cube->second;
	}
}

void CStudioModelEntity::ApplySpriteEngineData( const std::string& name, sprite::msprite_t* pSprite )
{
	const std::string spriteName = ToLower( modeldata::ToGamePath( name ) );

	//The extension is kept (flame3.spr.engine.json), so it is never taken for the engine data of a model.
	const auto jsonPath = filesystem::GetCsomvDataDir() / "engines" / std::filesystem::u8path( spriteName.substr( spriteName.rfind( '/' ) + 1 ) + ".engine.json" );

	std::error_code error;

	if( !std::filesystem::is_regular_file( jsonPath, error ) )
		return;

	const std::string jsonFile = jsonPath.u8string();

	util::JsonValue root;

	if( !modeldata::ReadFile( jsonFile, modeldata::Type::Hw, root ) || !root.Get( "sprites" ).IsObject() )
		return;

	//None if the file is for a sprite of the same name in another folder.
	const auto& sprites = root.Get( "sprites" ).AsObject();
	const auto itSprite = std::find_if( sprites.begin(), sprites.end(), [ & ]( const auto& entry ) { return ToLower( modeldata::ToGamePath( entry.first ) ) == spriteName; } );

	if( itSprite == sprites.end() || !itSprite->second.HasKey( "origin" ) )
		return;

	const auto& origin = itSprite->second.Get( "origin" );

	if( !origin.IsArray() || origin.AsArray().size() != 2 || !origin.AsArray()[ 0 ].IsNumber() || !origin.AsArray()[ 1 ].IsNumber() )
	{
		Warning( "'%s': \"origin\" must be [x, y]\n", jsonFile.c_str() );
		return;
	}

	sprite::SetSpriteOrigin( pSprite, origin.AsArray()[ 0 ].AsInt(), origin.AsArray()[ 1 ].AsInt() );

	Message( "Loaded sprite engine data from '%s'\n", jsonFile.c_str() );
}

void CStudioModelEntity::LoadVariants()
{
	m_EngineSkinModels.clear();

	if( !m_pModel )
		return;

	const auto modelPath = std::filesystem::u8path( m_pModel->GetFileName() );

	//The entries that name this model as their base.
	const auto addVariants = [ this ]( const util::JsonValue& root )
	{
		if( !root.Get( "models" ).IsObject() )
			return;

		for( const auto& [ path, entry ] : root.Get( "models" ).AsObject() )
		{
			if( !entry.HasKey( "basePath" ) || modeldata::GetPathKey( entry.GetString( "basePath" ) ) != modeldata::GetPathKey( m_pModel->GetFileName() ) )
				continue;

			if( std::any_of( m_EngineSkinModels.begin(), m_EngineSkinModels.end(), [ &, &path = path ]( const EngineSkinModel& skin ) { return modeldata::GetPathKey( skin.model ) == modeldata::GetPathKey( path ); } ) )
				continue;

			EngineSkinModel skin;
			skin.model = path;
			skin.texturePrefix = entry.GetString( "texturePrefix" );
			skin.note = entry.GetString( "note" );

			//The set of all three files, the client's ids first.
			for( const auto pData : { &m_ClientData, &m_ServerData, &m_EngineData } )
			{
				if( const auto pEntry = modeldata::FindModel( *pData, path ) )
					modeldata::AddToSet( *pEntry, "gameId", skin.weaponIds );
			}

			m_EngineSkinModels.push_back( std::move( skin ) );
		}
	};

	//The static table (sub_1800BD130).
	addVariants( m_EngineData );

	const auto& weaponData = GetWeaponDataTable( false );

	//A weapons/*.json record whose own v, p, w or s model is a static skin model (e.g. backfliphg2 739:
	//models/v_backfliphg_trans.mdl) uses it: its id picks the skin model too.
	for( auto& skin : m_EngineSkinModels )
	{
		const std::string model = ToLower( skin.model );

		for( const auto& weapon : weaponData.weapons )
		{
			const bool bUses = std::any_of( std::begin( weapon.models ), std::end( weapon.models ), [ & ]( const std::string& own )
			{
				return ToLower( own ) == model;
			} );

			if( bUses && std::find( skin.weaponIds.begin(), skin.weaponIds.end(), weapon.iInGameId ) == skin.weaponIds.end() )
				skin.weaponIds.push_back( weapon.iInGameId );
		}
	}

	//The run-time entries sub_180550D40 appends from the weapons/*.json records (sub_180B51180) whose base model is this
	//model. hw.dll indexes the table by the skin model name and keeps the first of a duplicated name ("skin model
	//duplicated!"), so a name in the static table, for this model or any other, is not added.
	{
		const std::string stem = ToLower( modelPath.stem().u8string() );
		const auto& staticSkinModels = GetStaticSkinModels();
		const size_t uiStatic = m_EngineSkinModels.size();
		size_t uiAdded = 0;

		for( const auto& entry : weaponData.skinModels )
		{
			if( ToLower( std::filesystem::u8path( entry.baseModel ).stem().u8string() ) != stem )
				continue;

			const std::string model = ToLower( entry.model );

			//Another model's static entry has the name: that one is drawn.
			if( staticSkinModels.count( model ) != 0
				&& std::none_of( m_EngineSkinModels.begin(), m_EngineSkinModels.begin() + uiStatic, [ & ]( const EngineSkinModel& skin ) { return ToLower( skin.model ) == model; } ) )
			{
				continue;
			}

			auto it = std::find_if( m_EngineSkinModels.begin(), m_EngineSkinModels.end(), [ & ]( const EngineSkinModel& skin )
			{
				return ToLower( skin.model ) == model;
			} );

			if( it != m_EngineSkinModels.end() )
			{
				//The same model from another record: its weapon id picks it too. A static entry is kept as it is.
				if( static_cast<size_t>( it - m_EngineSkinModels.begin() ) >= uiStatic
					&& std::find( it->weaponIds.begin(), it->weaponIds.end(), entry.iInGameId ) == it->weaponIds.end() )
				{
					it->weaponIds.push_back( entry.iInGameId );
				}

				continue;
			}

			EngineSkinModel skin;
			skin.model = entry.model;
			skin.texturePrefix = entry.texturePrefix;
			skin.weaponIds.push_back( entry.iInGameId );
			skin.note = entry.file;
			m_EngineSkinModels.push_back( std::move( skin ) );
			++uiAdded;
		}

		if( uiAdded > 0 )
		{
			Message( "Added %u skin models of '%s' from the weapon data (weapons/*.json)\n", static_cast<unsigned int>( uiAdded ),
				modelPath.filename().u8string().c_str() );
		}
	}

	//Variants only the client or server data has.
	addVariants( m_ClientData );
	addVariants( m_ServerData );

	//"v_19s1usas12.mdl, @19s1usas12_ (19s1usas12 - title (428))"
	for( auto& skin : m_EngineSkinModels )
	{
		skin.label = std::filesystem::u8path( skin.model ).filename().u8string();
		skin.label += skin.texturePrefix.empty() ? std::string( ", same textures" ) : ", " + skin.texturePrefix;

		if( !skin.weaponIds.empty() )
		{
			const auto& items = GetWeaponItemTable( false );

			std::string weapons;

			for( const int iId : skin.weaponIds )
			{
				if( !weapons.empty() )
					weapons += ", ";

				if( const auto pItem = items.Find( iId ) )
					weapons += ( pItem->title.empty() || pItem->title == pItem->name ? pItem->name : pItem->name + " - " + pItem->title )
						+ " (" + std::to_string( iId ) + ")";
				else
					weapons += std::to_string( iId );
			}

			skin.label += " (" + weapons + ")";
		}
	}
}

void CStudioModelEntity::ApplyEngineSkinModel()
{
	m_EngineSkinTextures.clear();

	if( m_iEngineSkinModel < 0 || static_cast<size_t>( m_iEngineSkinModel ) >= m_EngineSkinModels.size() )
		return;

	const auto& skin = m_EngineSkinModels[ static_cast<size_t>( m_iEngineSkinModel ) ];
	const std::string aliasStem = std::filesystem::u8path( skin.model ).stem().u8string();

	if( skin.texturePrefix.empty() )
	{
		ApplyAliasBindTex( *m_pModel, aliasStem, m_TextureOverrides, m_OverrideTextures, m_OverrideCubeTextures );
		return;
	}

	const studiohdr_t* const pTexHdr = m_pModel->GetTextureHeader();
	const mstudiotexture_t* const pTextures = pTexHdr->GetTextures();
	const std::string& modelFileName = m_pModel->GetFileName();

	std::vector<std::pair<int, GLuint>> cubes;

	//sub_18096B610: "<prefix><texture name>" replaces the texture when models/texture/ has it (sub_180553540).
	for( int i = 0; i < pTexHdr->numtextures; ++i )
	{
		EngineSkinTexture entry;
		entry.iTexture = i;
		entry.name = skin.texturePrefix + pTextures[ i ].name;

		const std::string fileName = studiomdl::ResolveGameFile( modelFileName, "models/texture/" + entry.name );

		int iWidth = 0, iHeight = 0;

		if( !fileName.empty()
			&& LoadOverrideImage( *m_pModel, i, fileName, entry.name, m_TextureOverrides, m_OverrideTextures, m_OverrideCubeTextures, cubes, iWidth, iHeight ) )
		{
			entry.resolved = fileName;
			Message( "Skin model %s: texture %d \"%s\" -> \"%s\" (%dx%d)\n", skin.model.c_str(), i, pTextures[ i ].name, fileName.c_str(), iWidth, iHeight );
		}

		m_EngineSkinTextures.push_back( std::move( entry ) );
	}

	ApplyAliasBindTex( *m_pModel, aliasStem, m_TextureOverrides, m_OverrideTextures, m_OverrideCubeTextures );
}

void CStudioModelEntity::SetEngineSkinModel( int iIndex )
{
	const auto hasOwnSettings = [ this ]()
	{
		const std::string path = GetVariantPath();
		return modeldata::HasOwnSettings( m_ClientData, path ) || modeldata::HasOwnSettings( m_ServerData, path );
	};

	const bool bHadSettings = hasOwnSettings();

	m_iEngineSkinModel = iIndex >= 0 && static_cast<size_t>( iIndex ) < m_EngineSkinModels.size() ? iIndex : -1;

	//Most variants are only a texture prefix and ids: what plays and the picks stay.
	if( bHadSettings || hasOwnSettings() )
		LoadModelData();
	else
		UpdateGameIdVariable();

	//The paints are keyed by the loaded model's name: the variant's.
	RefillWeaponPaints();
}

int CStudioModelEntity::GetSelectedWeaponId() const
{
	for( const auto& variable : m_ClientVariables )
	{
		if( variable.name == "gameId" && variable.model.empty() )
			return static_cast<int>( variable.values[ variable.iPicked >= 0 ? static_cast<size_t>( variable.iPicked ) : variable.uiDefault ].value.flNumber );
	}

	return 0;
}

bool CStudioModelEntity::IsMeleeWeapon() const
{
	const int iId = GetSelectedWeaponId();

	if( iId == 0 )
		return false;

	const auto pItem = GetWeaponItemTable( false ).Find( iId );

	return pItem && pItem->IsMelee();
}

bool CStudioModelEntity::IsIgnoringWeaponPaintItems()
{
	return g_bIgnoreWeaponPaintItems;
}

void CStudioModelEntity::SetIgnoreWeaponPaintItems( const bool bIgnore )
{
	g_bIgnoreWeaponPaintItems = bIgnore;
}

void CStudioModelEntity::RefillWeaponPaints()
{
	const int iPaint = m_iWeaponPaint;

	LoadWeaponPaintConfig();

	if( std::any_of( m_WeaponPaints.begin(), m_WeaponPaints.end(), [ = ]( const WeaponPaint& paint ) { return paint.iId == iPaint; } ) )
		m_iWeaponPaint = iPaint;

	RebuildTextureOverrides();
}

void CStudioModelEntity::ApplyWeaponPaint()
{
	BuildWeaponPaintOverrides( *m_pModel, m_WeaponPaints, m_iWeaponPaint, m_TextureOverrides, m_OverrideTextures, m_OverrideCubeTextures );
}

void CStudioModelEntity::LoadViewModelPartPaintConfig( ViewModelPart& part )
{
	part.paints.clear();
	part.paintFile.clear();

	if( !part.pModel )
		return;

	const std::string& partFileName = part.pModel->GetFileName();

	if( ReadWeaponPaints( partFileName, part.paints, part.paintFile ) )
		return;

	//As the main model (hw.dll sub_1806FB640): the header's name when the file name has no paints.
	const auto partPath = std::filesystem::u8path( partFileName );
	const std::string headerName = std::filesystem::u8path( part.pModel->GetStudioHeader()->name ).filename().u8string();

	if( !headerName.empty() && ToLower( headerName ) != ToLower( partPath.filename().u8string() ) )
		ReadWeaponPaints( ( partPath.parent_path() / std::filesystem::u8path( headerName ) ).u8string(), part.paints, part.paintFile );
}

void CStudioModelEntity::RebuildViewModelPartOverrides( ViewModelPart& part )
{
	part.textureOverrides.Free();

	if( !part.pModel )
		return;

	auto& set = part.textureOverrides;

	//A part follows the main model's skin model: the main alias name with the part's suffix (v_alterationammogunex_parts01 for
	//v_alterationammogun_parts01), whose json rebinds the part's textures.
	if( m_pModel && m_iEngineSkinModel >= 0 && static_cast<size_t>( m_iEngineSkinModel ) < m_EngineSkinModels.size() )
	{
		const std::string baseStem = ToLower( std::filesystem::u8path( m_pModel->GetFileName() ).stem().u8string() );
		const std::string aliasStem = std::filesystem::u8path( m_EngineSkinModels[ static_cast<size_t>( m_iEngineSkinModel ) ].model ).stem().u8string();
		const std::string partStem = std::filesystem::u8path( part.pModel->GetFileName() ).stem().u8string();

		if( ToLower( partStem ).rfind( baseStem, 0 ) == 0 && partStem.size() > baseStem.size() )
			ApplyAliasBindTex( *part.pModel, aliasStem + partStem.substr( baseStem.size() ), set.overrides, set.textures, set.cubeTextures );
	}

	BuildWeaponPaintOverrides( *part.pModel, part.paints, m_iWeaponPaint, set.overrides, set.textures, set.cubeTextures );

	if( !HasAnyOverride( set.overrides ) )
		set.overrides.clear();
}

CStudioModelEntity::PartTextureOverrides& CStudioModelEntity::PartTextureOverrides::operator=( PartTextureOverrides&& other ) noexcept
{
	if( this != &other )
	{
		Free();

		overrides = std::move( other.overrides );
		textures = std::move( other.textures );
		cubeTextures = std::move( other.cubeTextures );

		other.overrides.clear();
		other.textures.clear();
		other.cubeTextures.clear();
	}

	return *this;
}

void CStudioModelEntity::PartTextureOverrides::Free()
{
	if( !textures.empty() )
		glDeleteTextures( static_cast<GLsizei>( textures.size() ), textures.data() );

	if( !cubeTextures.empty() )
		glDeleteTextures( static_cast<GLsizei>( cubeTextures.size() ), cubeTextures.data() );

	textures.clear();
	cubeTextures.clear();
	overrides.clear();
}

void CStudioModelEntity::ApplyCharacterHands()
{
	if( g_CharacterHands.empty() )
		return;

	const std::string& modelFileName = m_pModel->GetFileName();

	if( !IsCharacterHandsTableLoaded() )
		LoadCharacterHandsTable();

	const auto& table = g_CharacterHandsTable;

	auto entry = std::find_if( table.entries.begin(), table.entries.end(),
		[ resource = ToLower( g_CharacterHands ) ]( const CharacterHands& hands ) { return ToLower( hands.resource ) == resource; } );

	if( entry == table.entries.end() || table.types.empty() )
		return;

	const studiohdr_t* const pTexHdr = m_pModel->GetTextureHeader();
	const mstudiotexture_t* const pTextures = pTexHdr->GetTextures();

	for( int i = 0; i < pTexHdr->numtextures; ++i )
	{
		//The name is copied in lower case (sub_180267A50); "#WWWHHH" is skipped when the name starts with it.
		std::string name = ToLower( std::string( pTextures[ i ].name, strnlen( pTextures[ i ].name, sizeof( pTextures[ i ].name ) ) ) );

		if( name.empty() )
			continue;

		if( name[ 0 ] == '#' )
		{
			if( name.size() <= 7 )
				continue;

			name = name.substr( 7 );
		}

		int iType = -1;

		for( size_t type = 0; type < table.types.size(); ++type )
		{
			if( EqualWithoutExtension( name, table.types[ type ].texture ) )
			{
				iType = static_cast<int>( type );
				break;
			}
		}

		if( iType < 0 )
			continue;

		HandTextureMatch match;
		match.iTexture = i;
		match.iType = iType;

		int iWidth = 0, iHeight = 0;
		std::vector<uint8_t> rgba;

		//The matched record first, then the others in table order (sub_180B7CCC0 for each).
		std::vector<int> order{ iType };

		for( int type = 0; type < static_cast<int>( table.types.size() ); ++type )
		{
			if( type != iType )
				order.push_back( type );
		}

		for( const int type : order )
		{
			const auto& record = table.types[ static_cast<size_t>( type ) ];
			const std::string gamePath = "gfx/tattoo/" + entry->resource + "_" + record.file;

			//Characters (tattooAble 0) try a DDS of the record's size first (sub_180B7CDC0), then the TGA.
			if( !entry->bTattooAble )
			{
				if( const auto ddsFile = studiomdl::ResolveGameFile( modelFileName, ReplaceExtension( gamePath, ".dds" ) ); !ddsFile.empty() )
				{
					if( studiomdl::LoadTextureImageFile( ddsFile, iWidth, iHeight, rgba ) && iWidth == record.iWidth && iHeight == record.iHeight )
					{
						match.iUsedType = type;
						match.resolved = ddsFile;
						break;
					}

					Warning( "Tattoo: %s is %dx%d, expected %dx%d; using tga\n", ddsFile.c_str(), iWidth, iHeight, record.iWidth, record.iHeight );
				}
			}

			if( const auto file = studiomdl::ResolveGameFile( modelFileName, gamePath ); !file.empty()
				&& studiomdl::LoadTextureImageFile( file, iWidth, iHeight, rgba ) )
			{
				match.iUsedType = type;
				match.resolved = file;
				break;
			}
		}

		if( match.iUsedType >= 0 )
		{
			//The texture height selects the record's coordinate size (sub_180B7C4F0 compares texture +72).
			int iUVWidth, iUVHeight;
			m_pModel->GetTextureUVSize( i, iUVWidth, iUVHeight );

			const auto& record = table.types[ static_cast<size_t>( iType ) ];

			const bool bRecordSize = record.iMatchHeight == iUVHeight && record.iWidth > 0 && record.iHeight > 0;

			//Some tattoos are only the forearm, drawn for the bottom left of a 512x512 hand skin.
			constexpr int TATTOO_ATLAS_SIZE = 512;

			const int iImageWidth = iWidth, iImageHeight = iHeight;

			if( entry->bTattooAble && ( iWidth < TATTOO_ATLAS_SIZE || iHeight < TATTOO_ATLAS_SIZE ) )
			{
				const int iAtlasUVWidth = bRecordSize ? record.iWidth : iUVWidth;
				const int iAtlasUVHeight = bRecordSize ? record.iHeight : iUVHeight;

				if( iAtlasUVWidth > 0 && iAtlasUVHeight > 0 )
				{
					studiomdl::PasteOntoSkin( m_pModel->GetTextureId( i ),
						iUVWidth * TATTOO_ATLAS_SIZE / iAtlasUVWidth, iUVHeight * TATTOO_ATLAS_SIZE / iAtlasUVHeight,
						TATTOO_ATLAS_SIZE, TATTOO_ATLAS_SIZE, iWidth, iHeight, rgba );
				}
			}

			const GLuint textureId = studiomdl::CreateTextureFromRGBA( rgba, iWidth, iHeight, pTextures[ i ].flags, false );

			if( textureId != 0 )
			{
				m_OverrideTextures.push_back( textureId );

				auto& textureOverride = m_TextureOverrides[ static_cast<size_t>( i ) ];

				textureOverride = {};
				textureOverride.textureId = textureId;

				if( bRecordSize )
				{
					textureOverride.uvWidth = record.iWidth;
					textureOverride.uvHeight = record.iHeight;
					match.bSizeChanged = true;
				}

				Message( "Character hands \"%s\": texture %d \"%s\" -> \"%s\" (%dx%d)%s\n", entry->resource.c_str(), i, pTextures[ i ].name,
					match.resolved.c_str(), iImageWidth, iImageHeight, match.bSizeChanged ? ", coordinates scaled to the hand table size" : "" );
			}
		}
		else
		{
			Warning( "Character hands \"%s\": no gfx/tattoo file for texture \"%s\"\n", entry->resource.c_str(), pTextures[ i ].name );
		}

		m_HandMatches.push_back( std::move( match ) );
	}
}
