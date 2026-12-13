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

#include "filesystem/CGameArchives.h"
#include "filesystem/DataLookup.h"

#include "CStudioModelEntity.h"

namespace
{
CStudioModelEntity::CharacterHandsTable g_CharacterHandsTable;
bool g_bCharacterHandsTableLoaded = false;

std::string g_CharacterHands;		//The selected character or tattoo, shared by every model.
int g_iLastWeaponPaint = 0;			//The last paint the user applied, applied again to the next model that has it.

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
		std::vector<uint8_t> rgba;

		if( !studiomdl::LoadTextureImageFile( fileName, iWidth, iHeight, rgba ) )
		{
			Warning( "Weapon paint %d (%s): could not load \"%s\"\n", it->iId, modelName.c_str(), fileName.c_str() );
			continue;
		}

		//TGA paints keep their alpha (the "$xa" ones blend with it); BMPs have none.
		const bool bKeepAlpha = ToLower( std::filesystem::u8path( fileName ).extension().u8string() ) == ".tga";

		const GLuint textureId = studiomdl::CreateTextureFromRGBA( rgba, iWidth, iHeight, pTextures[ texture.iIndex ].flags, bKeepAlpha );

		if( textureId == 0 )
			continue;

		textures.push_back( textureId );

		auto& textureOverride = overrides[ static_cast<size_t>( texture.iIndex ) ];

		textureOverride.textureId = textureId;

		//"$" anywhere in the name: its state replaces the model texture's (sub_1806FBE00).
		const studiomdl::TextureNameState nameState = studiomdl::CStudioModelConfig::DecodeTextureNameAnywhere( texture.file.c_str() );

		if( nameState.bPrefixed )
		{
			textureOverride.bNameState = true;
			textureOverride.nameState = nameState;
		}

		//The environment map belongs to the image: the paint's "@NN" token, or none.
		textureOverride.bEnvMap = true;

		if( const int tokenId = studiomdl::GetEnvMapTokenIdAnywhere( texture.file.c_str() ); tokenId >= 0 )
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
	m_iWeaponPaint = 0;

	if( !m_pModel )
		return;

	if( !ReadWeaponPaints( m_pModel->GetFileName(), m_WeaponPaints, m_WeaponPaintFile ) )
		return;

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

	LoadWeaponPaintConfig();

	for( auto& part : m_ViewModelParts )
		LoadViewModelPartPaintConfig( part );

	if( std::any_of( m_WeaponPaints.begin(), m_WeaponPaints.end(), [ = ]( const WeaponPaint& paint ) { return paint.iId == iPaint; } ) )
		m_iWeaponPaint = iPaint;

	RebuildTextureOverrides();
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

void CStudioModelEntity::ApplyWeaponPaint()
{
	BuildWeaponPaintOverrides( *m_pModel, m_WeaponPaints, m_iWeaponPaint, m_TextureOverrides, m_OverrideTextures, m_OverrideCubeTextures );
}

void CStudioModelEntity::LoadViewModelPartPaintConfig( ViewModelPart& part )
{
	part.paints.clear();
	part.paintFile.clear();

	if( part.pModel )
		ReadWeaponPaints( part.pModel->GetFileName(), part.paints, part.paintFile );
}

void CStudioModelEntity::RebuildViewModelPartOverrides( ViewModelPart& part )
{
	part.textureOverrides.Free();

	if( !part.pModel )
		return;

	auto& set = part.textureOverrides;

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
