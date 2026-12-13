#include <algorithm>
#include <cstdio>
#include <exception>
#include <filesystem>
#include <fstream>
#include <sstream>

#include <glm/geometric.hpp>

#include "shared/Logging.h"
#include "shared/CWorldTime.h"
#include "shared/Platform.h"

#include "shared/studiomodel/CStudioModel.h"
#include "shared/studiomodel/StudioEnvMap.h"

#include "filesystem/DataLookup.h"

#include "utility/Json.h"

#include "shared/renderer/studiomodel/IStudioModelRenderer.h"

#include "CStudioModelEntity.h"

//TODO: remove
extern studiomdl::IStudioModelRenderer* g_pStudioMdlRenderer;

void CStudioModelEntity::OnDestroy()
{
	m_ViewModelParts.clear();
	m_BodyPartUVScroll = {};

	FreeTextureOverrides();

	//TODO: once models are managed by a cache, don't do this
	delete m_pModel;

	BaseClass::OnDestroy();
}

bool CStudioModelEntity::Spawn()
{
	SetSequence( 0 );
	SetController( 0, 0.0f );
	SetController( 1, 0.0f );
	SetController( 2, 0.0f );
	SetController( 3, 0.0f );
	SetMouth( 0.0f );

	const studiohdr_t* pStudioHdr = m_pModel->GetStudioHeader();

	for( int n = 0; n < pStudioHdr->numbodyparts; ++n )
		SetBodygroup( n, 0 );

	SetSkin( 0 );

	return true;
}

void CStudioModelEntity::Draw( renderer::DrawFlags_t flags )
{
	studiomdl::CModelRenderInfo renderInfo;

	renderInfo.vecOrigin = GetOrigin();
	renderInfo.vecAngles = GetAngles();
	renderInfo.vecScale = GetScale();

	renderInfo.pModel = GetModel();

	renderInfo.flTransparency = GetTransparency();
	renderInfo.iSequence = GetSequence();
	renderInfo.flFrame = GetFrame();
	renderInfo.iBodygroup = GetBodygroup();
	renderInfo.iSkin = GetSkin();
	renderInfo.animScaleMode = GetAnimScaleMode();

	for( int iIndex = 0; iIndex < 2; ++iIndex )
	{
		renderInfo.iBlender[ iIndex ] = GetBlendingByIndex( iIndex );
	}

	for( int iIndex = 0; iIndex < 4; ++iIndex )
	{
		renderInfo.iController[ iIndex ] = GetControllerByIndex( iIndex );
	}

	renderInfo.iMouth = GetMouth();

	//The client's per-bodypart UV scroll; parts below copy it, as they are drawn with the view entity.
	if( HasBodyPartUVScroll() )
		renderInfo.pBodyPartUVScroll = m_BodyPartUVScroll.data();

	//Weapon paint and character hands.
	if( !m_TextureOverrides.empty() )
	{
		renderInfo.pTextureOverrides = m_TextureOverrides.data();
		renderInfo.iNumTextureOverrides = static_cast<int>( m_TextureOverrides.size() );
	}

	g_pStudioMdlRenderer->DrawModel( &renderInfo, flags );

	//View model parts: same origin, angles and controllers, their own model, sequence, body and skin
	//(client.dll sub_1814F0310 draws them with the view entity after the main model). Their bones are merged by name
	//onto the main model's bones (StudioMergeBones), so a part bone named like a main model bone follows it.
	for( const auto& part : m_ViewModelParts )
	{
		if( !part.bEnabled )
			continue;

		studiomdl::CModelRenderInfo partInfo = renderInfo;

		partInfo.bMergeBones = true;

		//The choice is for the main model's sequences; parts are view models.
		partInfo.animScaleMode = studiomdl::StudioAnimScaleMode::Default;

		//The part's own overrides (the main model's paint id in the part's paint table), indexed by its textures.
		const auto& overrides = part.textureOverrides.overrides;

		partInfo.pTextureOverrides = overrides.empty() ? nullptr : overrides.data();
		partInfo.iNumTextureOverrides = static_cast<int>( overrides.size() );

		partInfo.pModel = part.pModel.get();
		partInfo.flFrame = GetViewModelPartFrame( part, partInfo.iSequence );
		partInfo.iBodygroup = part.current.iBodygroup;
		partInfo.iSkin = part.current.iSkin < 0 ? GetSkin() : part.current.iSkin;

		g_pStudioMdlRenderer->DrawModel( &partInfo, flags );
	}

	//The parts cover the main model's markers (selected attachment, bones...): draw those again, without the meshes.
	if( std::any_of( m_ViewModelParts.begin(), m_ViewModelParts.end(), []( const auto& part ) { return part.bEnabled; } ) )
		g_pStudioMdlRenderer->DrawModel( &renderInfo, ( flags & renderer::DrawFlag::IS_VIEW_MODEL ) | renderer::DrawFlag::NODRAW );
}

float CStudioModelEntity::GetViewModelPartFrame( const ViewModelPart& part, int& iSequence ) const
{
	const studiohdr_t* const pHdr = part.pModel->GetStudioHeader();

	if( pHdr->numseq <= 0 )
	{
		iSequence = 0;
		return 0;
	}

	if( part.current.iSequence < 0 )
	{
		//Follow the main model: same sequence index and frame, limited to what the part has.
		iSequence = std::min( m_iSequence, pHdr->numseq - 1 );

		const mstudioseqdesc_t* const pseqdesc = pHdr->GetSequence( iSequence );

		return std::min( GetFrame(), static_cast<float>( std::max( 0, pseqdesc->numframes - 1 ) ) );
	}

	iSequence = std::min( part.current.iSequence, pHdr->numseq - 1 );

	const mstudioseqdesc_t* const pseqdesc = pHdr->GetSequence( iSequence );

	if( pseqdesc->numframes <= 1 )
		return 0;

	//Like the game's part record: start frame +16, frame rate +20, start time +24.
	const float flLast = static_cast<float>( pseqdesc->numframes - 1 );
	const float flElapsed = std::max( 0.0f, static_cast<float>( WorldTime.GetCurrentTime() - part.flStartTime ) );
	const float flFrame = std::max( 0.0f, part.current.flFrame + flElapsed * pseqdesc->fps * part.current.flFrameRate );

	if( pseqdesc->flags & STUDIO_LOOPING )
		return flFrame - static_cast<int>( flFrame / flLast ) * flLast;

	return std::min( flFrame, flLast );
}

namespace
{
/**
*	Finds a part model (UTF-8 path): an absolute path as given, else a game path ("models/v_x_parts.mdl", or
*	"v_x_parts.mdl" below models/) looked up like any game file (its file name next to the main model, data/,
*	data/<archive root>/, then the archives).
*/
std::string ResolveViewModelPartFile( const std::string& modelFileName, const std::string& partName )
{
	std::error_code error;

	const auto partPath = std::filesystem::u8path( partName );

	if( partPath.is_absolute() )
		return std::filesystem::is_regular_file( partPath, error ) ? partPath.u8string() : std::string();

	if( auto file = filesystem::ResolveFile( modelFileName, partName ); !file.empty() )
		return file.u8string();

	return filesystem::ResolveFile( modelFileName, "models/" + partName ).u8string();
}

int FindSequenceByName( const studiohdr_t* pHdr, const std::string& name )
{
	for( int i = 0; i < pHdr->numseq; ++i )
	{
		if( !strcasecmp( pHdr->GetSequence( i )->label, name.c_str() ) )
			return i;
	}

	return -2;
}

/**
*	Reads the record fields of a part or state object; keys that are missing keep their value in state.
*	"sequence": index or name, -1 follows the main model. "skin": index or "main" (the main model's skin).
*/
void ParseViewModelPartState( const util::JsonValue& item, const studiohdr_t* pHdr, const std::string& partFile,
	CStudioModelEntity::ViewModelPartState& state )
{
	if( item.HasKey( "name" ) )
		state.name = item.GetString( "name" );

	if( item.HasKey( "note" ) )
		state.note = item.GetString( "note" );

	if( item.HasKey( "sequence" ) )
	{
		const auto& sequence = item.Get( "sequence" );

		if( sequence.IsString() )
		{
			state.iSequence = FindSequenceByName( pHdr, sequence.AsString() );

			if( state.iSequence == -2 )
			{
				Warning( "View model part '%s': no sequence \"%s\", using 0\n", partFile.c_str(), sequence.AsString().c_str() );
				state.iSequence = 0;
			}
		}
		else
			state.iSequence = sequence.AsInt( 0 );
	}

	if( item.HasKey( "body" ) )
		state.iBodygroup = item.GetInt( "body", 0 );

	if( item.HasKey( "skin" ) )
	{
		const auto& skin = item.Get( "skin" );

		if( skin.IsString() )
			state.iSkin = !strcasecmp( skin.AsString().c_str(), "main" ) ? -1 : 0;
		else
			state.iSkin = skin.AsInt( 0 );
	}

	if( item.HasKey( "frame" ) )
		state.flFrame = item.GetFloat( "frame", 0.0f );

	if( item.HasKey( "frameRate" ) )
		state.flFrameRate = item.GetFloat( "frameRate", 1.0f );
}

std::string JsonEscape( const std::string& value )
{
	std::string result;
	result.reserve( value.size() + 2 );

	result += '"';

	for( const char c : value )
	{
		switch( c )
		{
		case '"': result += "\\\""; break;
		case '\\': result += "\\\\"; break;
		case '\n': result += "\\n"; break;
		case '\r': result += "\\r"; break;
		case '\t': result += "\\t"; break;
		default:
			if( static_cast<unsigned char>( c ) < 0x20 )
			{
				char szBuffer[ 8 ];
				std::snprintf( szBuffer, sizeof( szBuffer ), "\\u%04x", c );
				result += szBuffer;
			}
			else
				result += c;
			break;
		}
	}

	result += '"';

	return result;
}

std::string JsonNumber( const float flValue )
{
	char szBuffer[ 32 ];
	std::snprintf( szBuffer, sizeof( szBuffer ), "%g", flValue );
	return szBuffer;
}

void WriteViewModelPartState( std::ostream& stream, const CStudioModelEntity::ViewModelPartState& state,
	const studiohdr_t* pHdr, const bool bWithName )
{
	if( bWithName )
		stream << "\"name\": " << JsonEscape( state.name ) << ", ";

	if( state.iSequence >= 0 && state.iSequence < pHdr->numseq )
		stream << "\"sequence\": " << JsonEscape( pHdr->GetSequence( state.iSequence )->label );
	else
		stream << "\"sequence\": " << state.iSequence;

	stream << ", \"body\": " << state.iBodygroup;

	if( state.iSkin < 0 )
		stream << ", \"skin\": \"main\"";
	else
		stream << ", \"skin\": " << state.iSkin;

	stream << ", \"frame\": " << JsonNumber( state.flFrame ) << ", \"frameRate\": " << JsonNumber( state.flFrameRate );

	if( bWithName && !state.note.empty() )
		stream << ", \"note\": " << JsonEscape( state.note );
}
}

std::string CStudioModelEntity::GetDefaultClientConfigFile() const
{
	if( !m_pModel )
		return {};

	const std::string& modelFileName = m_pModel->GetFileName();
	const auto modelPath = std::filesystem::u8path( modelFileName );
	const auto fileName = std::filesystem::u8path( modelPath.stem().u8string() + ".client.json" );

	//Next to a model opened from the archives is the archive cache: such a model reads data/csomv/clients/ only.
	if( filesystem::IsOpenedFromArchives( modelFileName ) )
		return ( filesystem::GetCsomvDataDir() / "clients" / fileName ).u8string();

	return ( modelPath.parent_path() / fileName ).u8string();
}

studiomdl::BodyPartUVScroll CStudioModelEntity::GetBodyPartUVScroll( int iBodyPart ) const
{
	if( iBodyPart < 0 || iBodyPart >= studiomdl::MAX_UVSCROLL_BODYPARTS )
		return {};

	return m_BodyPartUVScroll[ iBodyPart ];
}

const std::string& CStudioModelEntity::GetBodyPartUVScrollNote( int iBodyPart ) const
{
	static const std::string EMPTY;

	if( iBodyPart < 0 || iBodyPart >= studiomdl::MAX_UVSCROLL_BODYPARTS )
		return EMPTY;

	return m_BodyPartUVScrollNotes[ iBodyPart ];
}

void CStudioModelEntity::SetBodyPartUVScroll( int iBodyPart, int iU, int iV )
{
	if( iBodyPart < 0 || iBodyPart >= studiomdl::MAX_UVSCROLL_BODYPARTS )
		return;

	m_BodyPartUVScroll[ iBodyPart ].iU = iU;
	m_BodyPartUVScroll[ iBodyPart ].iV = iV;
}

bool CStudioModelEntity::HasBodyPartUVScroll() const
{
	return std::any_of( m_BodyPartUVScroll.begin(), m_BodyPartUVScroll.end(),
		[]( const studiomdl::BodyPartUVScroll& scroll ) { return scroll.iU != 0 || scroll.iV != 0; } );
}

void CStudioModelEntity::LoadClientConfig()
{
	m_ViewModelParts.clear();
	m_BodyPartUVScroll = {};

	for( auto& note : m_BodyPartUVScrollNotes )
		note.clear();

	m_ClientConfigFile.clear();
	m_ClientConfigWeapon.clear();
	m_ClientConfigSource.clear();

	if( !m_pModel )
		return;

	const std::string& modelFileName = m_pModel->GetFileName();

	const auto modelPath = std::filesystem::u8path( modelFileName );
	const std::string stem = modelPath.stem().u8string();

	std::error_code error;

	//<model file stem>.client.json next to the model (not for a model opened from the archives), then
	//data/csomv/clients/ (the configs extracted from client.dll). No fallback: none means no client data.
	const auto fileName = std::filesystem::u8path( stem + ".client.json" );

	std::filesystem::path jsonPath;

	if( !filesystem::IsOpenedFromArchives( modelFileName ) )
	{
		if( auto local = modelPath.parent_path() / fileName; std::filesystem::is_regular_file( local, error ) )
			jsonPath = std::move( local );
	}

	if( jsonPath.empty() )
	{
		if( auto shared = filesystem::GetCsomvDataDir() / "clients" / fileName; std::filesystem::is_regular_file( shared, error ) )
			jsonPath = std::move( shared );
	}

	if( jsonPath.empty() )
		return;

	const std::string jsonFile = jsonPath.u8string();

	std::ifstream file( jsonPath, std::ios::in | std::ios::binary );

	if( !file.is_open() )
		return;

	std::ostringstream content;
	content << file.rdbuf();

	util::JsonValue root;
	std::string parseError;

	if( !util::JsonValue::Parse( content.str(), root, &parseError ) )
	{
		Warning( "Failed to parse '%s': %s\n", jsonFile.c_str(), parseError.c_str() );
		return;
	}

	if( !root.IsObject() )
	{
		Warning( "'%s': expected an object\n", jsonFile.c_str() );
		return;
	}

	m_ClientConfigFile = jsonFile;
	m_ClientConfigWeapon = root.GetString( "weapon" );
	m_ClientConfigSource = root.GetString( "source" );

	//"uvScroll": [ { "bodypart": 2, "u": 255, "v": 0, "note": "..." } ], speeds in 1/255 texture per second.
	if( root.HasKey( "uvScroll" ) && root.Get( "uvScroll" ).IsArray() )
	{
		for( const auto& item : root.Get( "uvScroll" ).AsArray() )
		{
			if( !item.IsObject() )
				continue;

			const int iBodyPart = item.GetInt( "bodypart", -1 );

			if( iBodyPart < 0 || iBodyPart >= studiomdl::MAX_UVSCROLL_BODYPARTS )
			{
				Warning( "'%s': uvScroll bodypart %d is outside 0-%d\n", jsonFile.c_str(), iBodyPart, studiomdl::MAX_UVSCROLL_BODYPARTS - 1 );
				continue;
			}

			m_BodyPartUVScroll[ iBodyPart ].iU = item.GetInt( "u", 0 );
			m_BodyPartUVScroll[ iBodyPart ].iV = item.GetInt( "v", 0 );
			m_BodyPartUVScrollNotes[ iBodyPart ] = item.GetString( "note" );
		}

		if( HasBodyPartUVScroll() )
			Message( "Loaded bodypart UV scroll from '%s'\n", jsonFile.c_str() );
	}

	if( !root.HasKey( "viewModelParts" ) || !root.Get( "viewModelParts" ).IsArray() )
		return;

	const float flNow = static_cast<float>( WorldTime.GetCurrentTime() );

	for( const auto& item : root.Get( "viewModelParts" ).AsArray() )
	{
		if( !item.IsObject() )
			continue;

		const std::string partName = item.GetString( "model" );

		if( partName.empty() )
			continue;

		const std::string partFile = ResolveViewModelPartFile( modelFileName, partName );

		if( partFile.empty() )
		{
			Warning( "View model part '%s' not found\n", partName.c_str() );
			continue;
		}

		ViewModelPart part;

		try
		{
			part.pModel = studiomdl::LoadStudioModel( partFile.c_str() );
		}
		catch( const std::exception& e )
		{
			Warning( "View model part '%s': %s\n", partFile.c_str(), e.what() );
			continue;
		}

		const studiohdr_t* const pHdr = part.pModel->GetStudioHeader();

		part.modelName = partName;
		part.note = item.GetString( "note" );
		part.iSlot = item.GetInt( "slot", static_cast<int>( m_ViewModelParts.size() ) );
		part.bEnabled = item.GetBool( "enabled", true );

		//Part-level fields are the custom state (and the only one in the old format).
		ParseViewModelPartState( item, pHdr, partFile, part.current );
		part.current.name.clear();
		part.current.note.clear();

		if( item.HasKey( "states" ) && item.Get( "states" ).IsArray() )
		{
			for( const auto& stateItem : item.Get( "states" ).AsArray() )
			{
				if( !stateItem.IsObject() )
					continue;

				ViewModelPartState state;
				ParseViewModelPartState( stateItem, pHdr, partFile, state );

				if( state.name.empty() )
					state.name = "State " + std::to_string( part.states.size() );

				part.states.emplace_back( std::move( state ) );
			}
		}

		//"state": index or name of the state to start in; without it, the first state unless the part sets a sequence.
		if( !part.states.empty() )
		{
			int iState = item.HasKey( "sequence" ) ? -1 : 0;

			if( item.HasKey( "state" ) )
			{
				const auto& stateKey = item.Get( "state" );

				if( stateKey.IsString() )
				{
					for( size_t i = 0; i < part.states.size(); ++i )
					{
						if( !strcasecmp( part.states[ i ].name.c_str(), stateKey.AsString().c_str() ) )
						{
							iState = static_cast<int>( i );
							break;
						}
					}
				}
				else
					iState = stateKey.AsInt( -1 );
			}

			if( iState >= 0 && static_cast<size_t>( iState ) < part.states.size() )
			{
				part.iState = iState;
				part.current = part.states[ iState ];
			}
		}

		part.flStartTime = flNow;

		Message( "Loaded view model part '%s'\n", partFile.c_str() );

		LoadViewModelPartPaintConfig( part );

		m_ViewModelParts.emplace_back( std::move( part ) );
	}
}

bool CStudioModelEntity::AddViewModelPart( const std::string& modelName )
{
	if( !m_pModel || modelName.empty() )
		return false;

	const std::string partFile = ResolveViewModelPartFile( m_pModel->GetFileName(), modelName );

	if( partFile.empty() )
	{
		Warning( "View model part '%s' not found\n", modelName.c_str() );
		return false;
	}

	ViewModelPart part;

	try
	{
		part.pModel = studiomdl::LoadStudioModel( partFile.c_str() );
	}
	catch( const std::exception& e )
	{
		Warning( "View model part '%s': %s\n", partFile.c_str(), e.what() );
		return false;
	}

	//Store a game path when the part is in a models folder, so the json works from either place.
	const auto partPath = std::filesystem::u8path( partFile );

	if( !strcasecmp( partPath.parent_path().filename().u8string().c_str(), "models" ) )
		part.modelName = "models/" + partPath.filename().u8string();
	else
		part.modelName = partPath.filename().u8string();

	part.iSlot = static_cast<int>( m_ViewModelParts.size() );
	part.flStartTime = static_cast<float>( WorldTime.GetCurrentTime() );

	LoadViewModelPartPaintConfig( part );
	RebuildViewModelPartOverrides( part );

	m_ViewModelParts.emplace_back( std::move( part ) );

	return true;
}

void CStudioModelEntity::ReloadClientConfig()
{
	LoadClientConfig();

	for( auto& part : m_ViewModelParts )
		RebuildViewModelPartOverrides( part );
}

void CStudioModelEntity::RemoveViewModelPart( size_t uiIndex )
{
	if( uiIndex < m_ViewModelParts.size() )
		m_ViewModelParts.erase( m_ViewModelParts.begin() + uiIndex );
}

void CStudioModelEntity::SetViewModelPartState( size_t uiIndex, int iState )
{
	if( uiIndex >= m_ViewModelParts.size() )
		return;

	auto& part = m_ViewModelParts[ uiIndex ];

	if( iState >= 0 && static_cast<size_t>( iState ) < part.states.size() )
	{
		part.iState = iState;
		part.current = part.states[ iState ];
	}
	else
		part.iState = -1;

	RestartViewModelPart( uiIndex );
}

void CStudioModelEntity::RestartViewModelPart( size_t uiIndex )
{
	if( uiIndex < m_ViewModelParts.size() )
		m_ViewModelParts[ uiIndex ].flStartTime = static_cast<float>( WorldTime.GetCurrentTime() );
}

bool CStudioModelEntity::SaveClientConfig( const std::string& fileName, std::string* pOutError ) const
{
	std::ostringstream stream;

	stream << "{\n";

	if( !m_ClientConfigWeapon.empty() )
		stream << "  \"weapon\": " << JsonEscape( m_ClientConfigWeapon ) << ",\n";

	if( !m_ClientConfigSource.empty() )
		stream << "  \"source\": " << JsonEscape( m_ClientConfigSource ) << ",\n";

	stream << "  \"uvScroll\": [";

	bool bFirstScroll = true;

	for( int i = 0; i < studiomdl::MAX_UVSCROLL_BODYPARTS; ++i )
	{
		const auto& scroll = m_BodyPartUVScroll[ i ];

		if( scroll.iU == 0 && scroll.iV == 0 )
			continue;

		stream << ( bFirstScroll ? "\n" : ",\n" ) << "    { \"bodypart\": " << i << ", \"u\": " << scroll.iU << ", \"v\": " << scroll.iV;

		if( !m_BodyPartUVScrollNotes[ i ].empty() )
			stream << ", \"note\": " << JsonEscape( m_BodyPartUVScrollNotes[ i ] );

		stream << " }";

		bFirstScroll = false;
	}

	stream << ( bFirstScroll ? "],\n" : "\n  ],\n" );

	stream << "  \"viewModelParts\": [";

	for( size_t i = 0; i < m_ViewModelParts.size(); ++i )
	{
		const auto& part = m_ViewModelParts[ i ];
		const studiohdr_t* const pHdr = part.pModel->GetStudioHeader();

		stream << ( i > 0 ? ",\n" : "\n" ) << "    {\n";
		stream << "      \"slot\": " << part.iSlot << ",\n";
		stream << "      \"model\": " << JsonEscape( part.modelName ) << ",\n";

		if( !part.note.empty() )
			stream << "      \"note\": " << JsonEscape( part.note ) << ",\n";

		if( !part.bEnabled )
			stream << "      \"enabled\": false,\n";

		if( part.iState >= 0 )
		{
			//The state is the start-up value; part-level fields would override it.
			stream << "      \"state\": " << JsonEscape( part.states[ part.iState ].name );
		}
		else
		{
			stream << "      ";
			WriteViewModelPartState( stream, part.current, pHdr, false );
		}

		if( !part.states.empty() )
		{
			stream << ",\n      \"states\": [";

			for( size_t s = 0; s < part.states.size(); ++s )
			{
				stream << ( s > 0 ? ",\n" : "\n" ) << "        { ";
				WriteViewModelPartState( stream, part.states[ s ], pHdr, true );
				stream << " }";
			}

			stream << "\n      ]";
		}

		stream << "\n    }";
	}

	stream << ( m_ViewModelParts.empty() ? "]\n}\n" : "\n  ]\n}\n" );

	std::ofstream file( std::filesystem::u8path( fileName ), std::ios::out | std::ios::binary | std::ios::trunc );

	if( !file.is_open() )
	{
		if( pOutError )
			*pOutError = "could not open the file for writing";
		return false;
	}

	const std::string text = stream.str();
	file.write( text.data(), static_cast<std::streamsize>( text.size() ) );

	if( !file )
	{
		if( pOutError )
			*pOutError = "write failed";
		return false;
	}

	return true;
}

float CStudioModelEntity::AdvanceFrame( float dt, const float flMax )
{
	if( !m_pModel )
		return 0.0;

	const studiohdr_t* pStudioHdr = m_pModel->GetStudioHeader();

	const mstudioseqdesc_t* pseqdesc = pStudioHdr->GetSequence( m_iSequence );

	if( dt == 0.0 )
	{
		dt = ( WorldTime.GetCurrentTime() - m_flAnimTime );
		if( dt <= 0.001 )
		{
			m_flAnimTime = WorldTime.GetCurrentTime();
			return 0.0;
		}
	}

	if( !m_flAnimTime )
		dt = 0.0;

	if( flMax != -1.f )
	{
		if( dt > flMax )
			dt = flMax;
	}

	const float flOldFrame = m_flFrame;

	bool shouldLoop;

	switch (m_LoopingMode)
	{
	case StudioLoopingMode::AlwaysLoop:
		shouldLoop = true;
		break;
	case StudioLoopingMode::NeverLoop:
		shouldLoop = false;
		break;
	case StudioLoopingMode::UseSequenceSetting:
		shouldLoop = (pseqdesc->flags & STUDIO_LOOPING) != 0;
		break;
	}

	const float flIncrement = dt * pseqdesc->fps * m_flFrameRate;

	if (m_flFrame < (pseqdesc->numframes - 1) || shouldLoop)
	{
		m_flFrame += flIncrement;
	}

	if( pseqdesc->numframes <= 1 )
	{
		m_flFrame = 0;
	}
	else
	{
		if (shouldLoop)
		{
			// wrap
			m_flFrame -= (int) (m_flFrame / (pseqdesc->numframes - 1)) * (pseqdesc->numframes - 1);
		}
		else if (m_flFrame >= (pseqdesc->numframes - 1))
		{
			//Clamp frame to the last valid frame index
			m_flFrame = static_cast<float>(pseqdesc->numframes - 1);
		}

		//Wrapped
		if( flOldFrame > m_flFrame )
		{
			m_flLastEventCheck = m_flFrame - flIncrement;
		}
	}

	m_flAnimTime = WorldTime.GetCurrentTime();

	return dt;
}

int CStudioModelEntity::GetAnimationEvent( CAnimEvent& event, float flStart, float flEnd, int index, const bool bAllowClientEvents )
{
	if( !m_pModel )
		return 0;

	const studiohdr_t* pStudioHdr = m_pModel->GetStudioHeader();

	if( m_iSequence >= pStudioHdr->numseq )
		return 0;

	int events = 0;

	const mstudioseqdesc_t* pseqdesc = pStudioHdr->GetSequence( m_iSequence );
	const mstudioevent_t* pevent = ( const mstudioevent_t * ) ( ( const byte * ) pStudioHdr + pseqdesc->eventindex );

	if( pseqdesc->numevents == 0 || index > pseqdesc->numevents )
		return 0;

	if( pseqdesc->numframes <= 1 )
	{
		flStart = 0;
		flEnd = 1.0;
	}

	for( ; index < pseqdesc->numevents; index++ )
	{
		//TODO: maybe leave it up to the listener to filter these out?
		if( !bAllowClientEvents )
		{
			// Don't send client-side events to the server AI
			if( pevent[ index ].event >= EVENT_CLIENT )
				continue;
		}

		if( ( pevent[ index ].frame >= flStart && pevent[ index ].frame < flEnd ) ||
			( ( pseqdesc->flags & STUDIO_LOOPING ) && flEnd >= pseqdesc->numframes - 1 && pevent[ index ].frame < flEnd - pseqdesc->numframes + 1 ) )
		{
			event.iEvent = pevent[ index ].event;
			event.pszOptions = pevent[ index ].options;
			return index + 1;
		}
	}
	return 0;
}

void CStudioModelEntity::DispatchAnimEvents( const bool bAllowClientEvents )
{
	if( !m_pModel )
	{
		Message( "Gibbed monster is thinking!\n" );
		return;
	}

	const studiohdr_t* pStudioHdr = m_pModel->GetStudioHeader();

	const mstudioseqdesc_t* pseqdesc = pStudioHdr->GetSequence( m_iSequence );

	//This is based on Source's DispatchAnimEvents. It fixes the bug where events don't get triggered, and get triggered multiple times due to the workaround.
	//Plays from previous frame to current. This differs from GoldSource in that GoldSource plays from current to predicted future frame.
	//This is more accurate, since it's based on actual frame data, rather than predicted frames, but results in events firing later than before.
	//The difference is ~0.1 seconds when running at 60 FPS. On dedicated servers the difference will be smaller if the tick rate is higher.
	float flStart = m_flLastEventCheck;
	float flEnd = m_flFrame;
	m_flLastEventCheck = m_flFrame;

	CAnimEvent event;

	int index = 0;

	while( ( index = GetAnimationEvent( event, flStart, flEnd, index, bAllowClientEvents ) ) != 0 )
	{
		HandleAnimEvent( event );
	}
}

void CStudioModelEntity::HandleAnimEvent( const CAnimEvent& event )
{
}

int CStudioModelEntity::SetFrame( const int iFrame )
{
	if( iFrame == -1 )
		return static_cast<int>( m_flFrame );

	if( !m_pModel )
		return 0;

	mstudioseqdesc_t* pseqdesc = m_pModel->GetStudioHeader()->GetSequence( m_iSequence );

	m_flFrame = static_cast<float>( iFrame );

	if( pseqdesc->numframes <= 1 )
	{
		m_flFrame = 0;
	}
	else
	{
		// wrap
		m_flFrame -= ( int ) ( m_flFrame / ( pseqdesc->numframes - 1 ) ) * ( pseqdesc->numframes - 1 );
	}

	m_flAnimTime = WorldTime.GetCurrentTime();

	return static_cast<int>( m_flFrame );
}

void CStudioModelEntity::SetModel( studiomdl::CStudioModel* pModel )
{
	//TODO: release old model.
	m_pModel = pModel;

	LoadClientConfig();

	LoadWeaponPaintConfig();
	RebuildTextureOverrides();

	//TODO: reinit entity settings
}

int CStudioModelEntity::GetNumFrames() const
{
	const mstudioseqdesc_t* const pseqdesc = m_pModel->GetStudioHeader()->GetSequence( m_iSequence );

	return pseqdesc->numframes;
}

int CStudioModelEntity::SetSequence( const int iSequence )
{
	if( iSequence > m_pModel->GetStudioHeader()->numseq )
		return m_iSequence;

	m_iSequence = iSequence;
	m_flFrame = 0;
	m_flLastEventCheck = 0;

	//The game changes a part's record together with the main animation (e.g. change_start), so restart them here.
	for( size_t i = 0; i < m_ViewModelParts.size(); ++i )
		RestartViewModelPart( i );

	return m_iSequence;
}

void CStudioModelEntity::GetSequenceInfo( float& flFrameRate, float& flGroundSpeed ) const
{
	const mstudioseqdesc_t* pseqdesc = m_pModel->GetStudioHeader()->GetSequence( m_iSequence );

	if( pseqdesc->numframes > 1 )
	{
		flFrameRate = pseqdesc->fps;
		flGroundSpeed = static_cast<float>( glm::length( pseqdesc->linearmovement ) );
		flGroundSpeed = flGroundSpeed * pseqdesc->fps / ( pseqdesc->numframes - 1 );
	}
	else
	{
		flFrameRate = 256.0;
		flGroundSpeed = 0.0;
	}
}

int CStudioModelEntity::SetBodygroup( const int iBodygroup, const int iValue )
{
	if( !m_pModel )
		return 0;

	if( iBodygroup > m_pModel->GetStudioHeader()->numbodyparts )
		return -1;

	if( m_pModel->CalculateBodygroup( iBodygroup, iValue, m_iBodygroup ) )
		return iValue;

	return -1;
}

int CStudioModelEntity::SetSkin( const int iSkin )
{
	if( !m_pModel )
		return 0;

	if( iSkin < m_pModel->GetTextureHeader()->numskinfamilies )
	{
		m_iSkin = iSkin;
	}

	return m_iSkin;
}

byte CStudioModelEntity::GetControllerByIndex( const int iController ) const
{
	assert( iController >= 0 && iController < STUDIO_MAX_CONTROLLERS );

	return m_uiController[ iController ];
}

float CStudioModelEntity::GetControllerValue( const int iController ) const
{
	if( !m_pModel )
		return 0.0f;

	if( iController < 0 || iController >= STUDIO_TOTAL_CONTROLLERS )
		return 0;

	const studiohdr_t* pStudioHdr = m_pModel->GetStudioHeader();

	const mstudiobonecontroller_t* pbonecontroller = pStudioHdr->GetBoneControllers();

	// find first controller that matches the index
	int i;

	for( i = 0; i < pStudioHdr->numbonecontrollers; ++i, ++pbonecontroller )
	{
		if( pbonecontroller->index == iController )
			break;
	}

	if( i >= pStudioHdr->numbonecontrollers )
		return 0;

	byte uiValue;

	if( iController == STUDIO_MOUTH_CONTROLLER )
		uiValue = m_uiMouth;
	else
		uiValue = m_uiController[ iController ];

	return static_cast<float>( uiValue * ( 1.0 / 255.0 ) * ( pbonecontroller->end - pbonecontroller->start ) + pbonecontroller->start );
}

float CStudioModelEntity::SetController( const int iController, float flValue )
{
	if( !m_pModel )
		return 0.0f;

	const studiohdr_t* pStudioHdr = m_pModel->GetStudioHeader();

	const mstudiobonecontroller_t* pbonecontroller = pStudioHdr->GetBoneControllers();

	// find first controller that matches the index
	int i;

	for( i = 0; i < pStudioHdr->numbonecontrollers; ++i, ++pbonecontroller )
	{
		if( pbonecontroller->index == iController )
			break;
	}

	if( i >= pStudioHdr->numbonecontrollers )
		return flValue;

	// wrap 0..360 if it's a rotational controller
	if( pbonecontroller->type & ( STUDIO_XR | STUDIO_YR | STUDIO_ZR ) )
	{
		// ugly hack, invert value if end < start
		if( pbonecontroller->end < pbonecontroller->start )
			flValue = -flValue;

		// does the controller not wrap?
		if( pbonecontroller->start + 359.0 >= pbonecontroller->end )
		{
			if( flValue >( ( pbonecontroller->start + pbonecontroller->end ) / 2.0 ) + 180 )
				flValue = flValue - 360;
			if( flValue < ( ( pbonecontroller->start + pbonecontroller->end ) / 2.0 ) - 180 )
				flValue = flValue + 360;
		}
		else
		{
			if( flValue > 360 )
				flValue = static_cast<float>( flValue - ( int ) ( flValue / 360.0 ) * 360.0 );
			else if( flValue < 0 )
				flValue = static_cast<float>( flValue + ( int ) ( ( flValue / -360.0 ) + 1 ) * 360.0 );
		}
	}

	int setting = ( int ) ( 255 * ( flValue - pbonecontroller->start ) /
		( pbonecontroller->end - pbonecontroller->start ) );

	if( setting < 0 ) setting = 0;
	if( setting > 255 ) setting = 255;
	m_uiController[ iController ] = setting;

	return static_cast<float>( setting * ( 1.0 / 255.0 ) * ( pbonecontroller->end - pbonecontroller->start ) + pbonecontroller->start );
}

float CStudioModelEntity::SetMouth( float flValue )
{
	if( !m_pModel )
		return 0.0f;

	const studiohdr_t* pStudioHdr = m_pModel->GetStudioHeader();

	const mstudiobonecontroller_t* pbonecontroller = pStudioHdr->GetBoneControllers();

	// find first controller that matches the mouth
	for( int i = 0; i < pStudioHdr->numbonecontrollers; ++i, ++pbonecontroller )
	{
		if( pbonecontroller->index == STUDIO_MOUTH_CONTROLLER )
			break;
	}

	// wrap 0..360 if it's a rotational controller
	if( pbonecontroller->type & ( STUDIO_XR | STUDIO_YR | STUDIO_ZR ) )
	{
		// ugly hack, invert value if end < start
		if( pbonecontroller->end < pbonecontroller->start )
			flValue = -flValue;

		// does the controller not wrap?
		if( pbonecontroller->start + 359.0 >= pbonecontroller->end )
		{
			if( flValue >( ( pbonecontroller->start + pbonecontroller->end ) / 2.0 ) + 180 )
				flValue = flValue - 360;
			if( flValue < ( ( pbonecontroller->start + pbonecontroller->end ) / 2.0 ) - 180 )
				flValue = flValue + 360;
		}
		else
		{
			if( flValue > 360 )
				flValue = static_cast<float>( flValue - ( int ) ( flValue / 360.0 ) * 360.0 );
			else if( flValue < 0 )
				flValue = static_cast<float>( flValue + ( int ) ( ( flValue / -360.0 ) + 1 ) * 360.0 );
		}
	}

	int setting = ( int ) ( 64 * ( flValue - pbonecontroller->start ) / ( pbonecontroller->end - pbonecontroller->start ) );

	if( setting < 0 ) setting = 0;
	if( setting > 64 ) setting = 64;
	m_uiMouth = setting;

	return static_cast<float>( setting * ( 1.0 / 64.0 ) * ( pbonecontroller->end - pbonecontroller->start ) + pbonecontroller->start );
}

byte CStudioModelEntity::GetBlendingByIndex( const int iBlender ) const
{
	assert( iBlender >= 0 && iBlender < STUDIO_MAX_BLENDERS );

	return m_uiBlending[ iBlender ];
}

float CStudioModelEntity::GetBlendingValue( const int iBlender ) const
{
	if( !m_pModel )
		return 0.0f;

	if( iBlender < 0 || iBlender >= STUDIO_MAX_BLENDERS )
		return 0;

	const studiohdr_t* pStudioHdr = m_pModel->GetStudioHeader();

	const mstudioseqdesc_t* pseqdesc = pStudioHdr->GetSequence( m_iSequence );

	if( pseqdesc->blendtype[ iBlender ] == 0 )
		return 0;

	return static_cast<float>( m_uiBlending[ iBlender ] * ( 1.0 / 255.0 ) * ( pseqdesc->blendend[ iBlender ] - pseqdesc->blendstart[ iBlender ] ) + pseqdesc->blendstart[ iBlender ] );
}

float CStudioModelEntity::SetBlending( const int iBlender, float flValue )
{
	if( !m_pModel )
		return 0.0f;

	if( iBlender < 0 || iBlender >= STUDIO_MAX_BLENDERS )
		return 0;

	const studiohdr_t* pStudioHdr = m_pModel->GetStudioHeader();

	const mstudioseqdesc_t* pseqdesc = pStudioHdr->GetSequence( m_iSequence );

	if( pseqdesc->blendtype[ iBlender ] == 0 )
		return flValue;

	if( pseqdesc->blendtype[ iBlender ] & ( STUDIO_XR | STUDIO_YR | STUDIO_ZR ) )
	{
		// ugly hack, invert value if end < start
		if( pseqdesc->blendend[ iBlender ] < pseqdesc->blendstart[ iBlender ] )
			flValue = -flValue;

		// does the controller not wrap?
		if( pseqdesc->blendstart[ iBlender ] + 359.0 >= pseqdesc->blendend[ iBlender ] )
		{
			if( flValue > ( ( pseqdesc->blendstart[ iBlender ] + pseqdesc->blendend[ iBlender ] ) / 2.0 ) + 180 )
				flValue = flValue - 360;
			if( flValue < ( ( pseqdesc->blendstart[ iBlender ] + pseqdesc->blendend[ iBlender ] ) / 2.0 ) - 180 )
				flValue = flValue + 360;
		}
	}

	int setting = ( int ) ( 255 * ( flValue - pseqdesc->blendstart[ iBlender ] ) / ( pseqdesc->blendend[ iBlender ] - pseqdesc->blendstart[ iBlender ] ) );

	if( setting < 0 ) setting = 0;
	if( setting > 255 ) setting = 255;

	m_uiBlending[ iBlender ] = setting;

	return static_cast<float>( setting * ( 1.0 / 255.0 ) * ( pseqdesc->blendend[ iBlender ] - pseqdesc->blendstart[ iBlender ] ) + pseqdesc->blendstart[ iBlender ] );
}

void CStudioModelEntity::ExtractBbox( glm::vec3& vecMins, glm::vec3& vecMaxs ) const
{
	const mstudioseqdesc_t* pseqdesc = m_pModel->GetStudioHeader()->GetSequence( m_iSequence );

	vecMins = pseqdesc->bbmin;
	vecMaxs = pseqdesc->bbmax;
}

mstudiomodel_t* CStudioModelEntity::GetModelByBodyPart( const int iBodyPart ) const
{
	return m_pModel->GetModelByBodyPart( m_iBodygroup, iBodyPart );
}

CStudioModelEntity::MeshList_t CStudioModelEntity::ComputeMeshList( const int iTexture ) const
{
	const studiomdl::CStudioModel* pStudioModel = GetModel();

	assert( pStudioModel );

	MeshList_t meshes;

	const auto pStudioHdr = pStudioModel->GetStudioHeader();

	const auto textureHeader = pStudioModel->GetTextureHeader();

	const short* const pskinref = textureHeader->GetSkins();

	int iBodygroup = 0;

	for( int iBodyPart = 0; iBodyPart < pStudioHdr->numbodyparts; ++iBodyPart )
	{
		mstudiobodyparts_t *pbodypart = pStudioHdr->GetBodypart( iBodyPart );

		for( int iModel = 0; iModel < pbodypart->nummodels; ++iModel )
		{
			pStudioModel->CalculateBodygroup( iBodyPart, iModel, iBodygroup );

			mstudiomodel_t* pModel = pStudioModel->GetModelByBodyPart( iBodygroup, iBodyPart );

			for( int iMesh = 0; iMesh < pModel->nummesh; ++iMesh )
			{
				const mstudiomesh_t* pMesh = ((const mstudiomesh_t*) ((const byte*) pStudioModel->GetStudioHeader() + pModel->meshindex)) + iMesh;

				//Check each skin family to detect textures used only by alternate skins (e.g. scientist hands)
				for (int skinFamily = 0; skinFamily < textureHeader->numskinfamilies; ++skinFamily)
				{
					if (pskinref[(skinFamily * textureHeader->numskinref) + pMesh->skinref] == iTexture)
					{
						meshes.push_back(pMesh);
						break;
					}
				}
			}
		}
	}

	return meshes;
}