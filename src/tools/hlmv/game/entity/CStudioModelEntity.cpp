#include <algorithm>
#include <cstdio>
#include <exception>
#include <filesystem>
#include <fstream>
#include <sstream>

#include <glm/geometric.hpp>
#include <glm/gtc/matrix_transform.hpp>

#include "shared/Logging.h"
#include "shared/CWorldTime.h"
#include "shared/Platform.h"

#include "shared/studiomodel/CStudioModel.h"
#include "shared/studiomodel/StudioEnvMap.h"

#include "filesystem/CGameArchives.h"
#include "filesystem/DataLookup.h"

#include "engine/shared/sprite/sprite.h"
#include "engine/shared/sprite/CSprite.h"

#include "utility/Json.h"

#include "cvar/CVar.h"

#include "game/EffectEvents.h"

#include "shared/renderer/studiomodel/IStudioModelRenderer.h"

#include "CStudioModelEntity.h"

//TODO: remove
extern studiomdl::IStudioModelRenderer* g_pStudioMdlRenderer;

//The game's client command "gunsmoke" (client.dll sub_18146B940, registered by sub_18145FDC0) toggles byte_182D1E8F8,
//off at start; the fire handlers make their smoke puffs (sub_180ED95A0) only while it is on. A value here.
static cvar::CCVar gunsmoke(
	"gunsmoke",
	cvar::CCVarArgsBuilder()
	.HelpInfo( "If non-zero, the fire handlers make their gun smoke (the game's gunsmoke command, off by default)" )
	.FloatValue( 0 )
	.Flags( cvar::Flag::ARCHIVE )
);

namespace
{
CStudioModelEntity::ClientValue ReadClientValue( const util::JsonValue& value )
{
	CStudioModelEntity::ClientValue result;

	if( value.IsString() )
	{
		result.bString = true;
		result.string = value.AsString();
	}
	else if( value.IsBool() )
		result.flNumber = value.AsBool() ? 1 : 0;
	else
		result.flNumber = value.AsDouble();

	return result;
}

//"when": { "<variable>": <value> } or { "<variable>": { "<op>": <value>, "mod": n } }; all must hold.
void ReadClientConditions( const util::JsonValue& when, const std::vector<CStudioModelEntity::ClientVariable>& variables,
	const std::string& jsonFile, const std::string& context, std::vector<CStudioModelEntity::ClientCondition>& conditions )
{
	if( !when.IsObject() )
		return;

	for( const auto& [ name, test ] : when.AsObject() )
	{
		if( !std::any_of( variables.begin(), variables.end(), [ &name = name ]( const CStudioModelEntity::ClientVariable& variable ) { return variable.name == name; } ) )
			Warning( "'%s': %s tests undeclared variable '%s' (never matches)\n", jsonFile.c_str(), context.c_str(), name.c_str() );

		if( !test.IsObject() )
		{
			CStudioModelEntity::ClientCondition condition;
			condition.variable = name;
			condition.value = ReadClientValue( test );
			conditions.push_back( std::move( condition ) );
			continue;
		}

		const int iMod = test.GetInt( "mod", 0 );

		for( const auto& [ op, operand ] : test.AsObject() )
		{
			if( op == "mod" )
				continue;

			if( op != "==" && op != "!=" && op != "<" && op != "<=" && op != ">" && op != ">=" )
			{
				Warning( "'%s': %s: unknown operator '%s' for '%s'\n", jsonFile.c_str(), context.c_str(), op.c_str(), name.c_str() );
				continue;
			}

			CStudioModelEntity::ClientCondition condition;
			condition.variable = name;
			condition.op = op;
			condition.iMod = iMod;
			condition.value = ReadClientValue( operand );
			conditions.push_back( std::move( condition ) );
		}
	}
}

/**
*	Reads a json's "sequenceEffects" (client or server data, same format) and appends them to effects.
*/
void ReadSequenceEffects( const util::JsonValue& root, const std::string& jsonFile, CStudioModelEntity::DataType source,
	const std::vector<CStudioModelEntity::ClientVariable>& variables, std::vector<CStudioModelEntity::ClientSequenceEffect>& effects )
{
	using ClientSequenceEffect = CStudioModelEntity::ClientSequenceEffect;
	using ClientEffectStep = CStudioModelEntity::ClientEffectStep;

	if( root.HasKey( "sequenceEffects" ) && root.Get( "sequenceEffects" ).IsArray() )
	{
		for( const auto& item : root.Get( "sequenceEffects" ).AsArray() )
		{
			if( !item.IsObject() || !item.HasKey( "steps" ) || !item.Get( "steps" ).IsArray() )
				continue;

			ClientSequenceEffect effect;

			effect.bEveryLoop = item.GetBool( "everyLoop", false );

			if( item.HasKey( "sequences" ) && item.Get( "sequences" ).IsArray() )
			{
				for( const auto& pattern : item.Get( "sequences" ).AsArray() )
					effect.sequencePatterns.push_back( CStudioModelEntity::ParseSequenceSpec( pattern ) );
			}

			//"when" on the entry (all steps) and on single steps, as for sounds; the client's variables (weaponId built in).
			if( item.HasKey( "when" ) )
				ReadClientConditions( item.Get( "when" ), variables, jsonFile, "sequenceEffects entry", effect.conditions );

			for( const auto& stepItem : item.Get( "steps" ).AsArray() )
			{
				if( !stepItem.IsObject() )
					continue;

				ClientEffectStep step;

				if( stepItem.HasKey( "attach" ) )
				{
					step.type = stepItem.GetBool( "model", false ) ? ClientEffectStep::Type::AttachModel : ClientEffectStep::Type::Attach;

					//"sequence" (a model effect): a sequence name, or a list of names (one at random; a name twice is twice
					//as likely, like RandomLong's repeated index). Numbers still work: one index, or [ min, max ].
					if( stepItem.HasKey( "sequence" ) )
					{
						const auto& sequence = stepItem.Get( "sequence" );

						if( sequence.IsString() )
							step.sequenceNames.push_back( sequence.AsString() );
						else if( sequence.IsArray() && !sequence.AsArray().empty() && sequence.AsArray()[ 0 ].IsString() )
						{
							for( const auto& name : sequence.AsArray() )
								step.sequenceNames.push_back( name.AsString() );
						}
						else if( sequence.IsArray() && sequence.AsArray().size() >= 2 )
						{
							step.iSequenceMin = sequence.AsArray()[ 0 ].AsInt();
							step.iSequenceMax = sequence.AsArray()[ 1 ].AsInt();
						}
						else if( sequence.IsNumber() )
							step.iSequenceMin = step.iSequenceMax = sequence.AsInt();

						if( step.iSequenceMax < step.iSequenceMin )
							std::swap( step.iSequenceMin, step.iSequenceMax );
					}

					step.sprite = stepItem.GetString( "attach" );
					step.leftHandSprite = stepItem.GetString( "leftHandSprite" );
					step.iAttachment = stepItem.GetInt( "attachment", 0 );
					step.flScale = stepItem.GetFloat( "scale", 0.1f );
					//A sprite animates at "fps" frames per second (default 10); a model plays its sequence at its own rate times "speedMultiplier" (default 1).
					step.flFrameRate = stepItem.GetBool( "model", false ) ? stepItem.GetFloat( "speedMultiplier", 1.0f ) : stepItem.GetFloat( "fps", 10.0f );
					step.iFlags = stepItem.GetInt( "flags", 0 );
					step.flLife = stepItem.GetFloat( "life", 0.0f );
					step.bSkipIfLast = stepItem.GetBool( "skipIfLast", false );
				}
				else if( stepItem.HasKey( "remove" ) )
				{
					step.type = ClientEffectStep::Type::Remove;
					step.bRemoveAll = stepItem.GetString( "remove" ) == "all";
				}
				else if( stepItem.HasKey( "loopSound" ) )
				{
					step.type = ClientEffectStep::Type::LoopSound;
					step.sample = stepItem.GetString( "loopSound" );
					step.flInterval = stepItem.GetFloat( "interval", 0.0f );
					step.bRepeat = stepItem.GetBool( "repeat", true );
					step.bContinue = stepItem.GetBool( "continue", false );

					//Optional: a server sound repeated on a timer uses its own channel, volume and pitch range; the idle
					//sound's are CHAN_AUTO, 1 and 100.
					step.iChannel = stepItem.GetInt( "channel", 0 );
					step.flVolume = stepItem.GetFloat( "volume", 1.0f );

					if( stepItem.HasKey( "pitch" ) && stepItem.Get( "pitch" ).IsArray() && stepItem.Get( "pitch" ).AsArray().size() >= 2 )
					{
						step.iPitchMin = stepItem.Get( "pitch" ).AsArray()[ 0 ].AsInt();
						step.iPitchMax = stepItem.Get( "pitch" ).AsArray()[ 1 ].AsInt();
					}
					else
						step.iPitchMin = step.iPitchMax = stepItem.GetInt( "pitch", 100 );
				}
				else if( stepItem.HasKey( "stopSound" ) )
				{
					//true: the idle sound; a sample or a list: the engine's StopSound of those samples on "channel" (default
					//CHAN_AUTO), wherever they play from (mdl events too).
					step.type = ClientEffectStep::Type::StopSound;
					step.iChannel = stepItem.GetInt( "channel", 0 );

					const auto& stop = stepItem.Get( "stopSound" );

					if( stop.IsArray() )
					{
						for( const auto& sample : stop.AsArray() )
							step.samples.push_back( sample.AsString() );
					}
					else if( stop.IsString() )
						step.samples.push_back( stop.AsString() );
				}
				else if( stepItem.HasKey( "sound" ) )
				{
					//"sound": a sample or a list to pick from at random; "volume"; "pitch": [ min, max ] or one number.
					step.type = ClientEffectStep::Type::Sound;
					step.iChannel = stepItem.GetInt( "channel", 0 );

					const auto& sound = stepItem.Get( "sound" );

					if( sound.IsArray() )
					{
						for( const auto& sample : sound.AsArray() )
							step.samples.push_back( sample.AsString() );
					}
					else
						step.samples.push_back( sound.AsString() );

					step.flVolume = stepItem.GetFloat( "volume", 1.0f );

					if( stepItem.HasKey( "pitch" ) && stepItem.Get( "pitch" ).IsArray() && stepItem.Get( "pitch" ).AsArray().size() >= 2 )
					{
						step.iPitchMin = stepItem.Get( "pitch" ).AsArray()[ 0 ].AsInt();
						step.iPitchMax = stepItem.Get( "pitch" ).AsArray()[ 1 ].AsInt();
					}
					else
						step.iPitchMin = step.iPitchMax = stepItem.GetInt( "pitch", 100 );
				}
				else
				{
					Warning( "'%s': sequenceEffects step without attach, remove, loopSound, stopSound or sound\n", jsonFile.c_str() );
					continue;
				}

				if( stepItem.HasKey( "when" ) )
					ReadClientConditions( stepItem.Get( "when" ), variables, jsonFile, "sequenceEffects step", step.conditions );

				effect.steps.push_back( std::move( step ) );
			}

			effect.source = source;
			effects.push_back( std::move( effect ) );
		}
	}
}


//'*' matches any text (also none), other characters match themselves, case ignored.
bool MatchLabelPattern( const char* pszPattern, const char* pszText )
{
	if( *pszPattern == '\0' )
		return *pszText == '\0';

	if( *pszPattern == '*' )
		return MatchLabelPattern( pszPattern + 1, pszText ) || ( *pszText && MatchLabelPattern( pszPattern, pszText + 1 ) );

	return *pszText && std::tolower( static_cast<unsigned char>( *pszPattern ) ) == std::tolower( static_cast<unsigned char>( *pszText ) )
		&& MatchLabelPattern( pszPattern + 1, pszText + 1 );
}
}

CStudioModelEntity::SequenceSpec CStudioModelEntity::ParseSequenceSpec( const util::JsonValue& value )
{
	SequenceSpec spec;

	if( value.IsNumber() )
		spec.iIndex = std::max( 0, value.AsInt() );
	else
		spec.pattern = value.AsString();

	return spec;
}

bool CStudioModelEntity::SequenceMatches( const SequenceSpec& spec, const int iSequence, const char* const pszLabel )
{
	return spec.iIndex >= 0 ? spec.iIndex == iSequence : MatchLabelPattern( spec.pattern.c_str(), pszLabel ? pszLabel : "" );
}

std::string CStudioModelEntity::ClientValue::ToString() const
{
	if( bString )
		return string;

	char szBuffer[ 64 ];
	snprintf( szBuffer, sizeof( szBuffer ), "%g", flNumber );
	return szBuffer;
}

void CStudioModelEntity::SetClientVariablePick( const size_t uiVariable, const int iPicked )
{
	if( uiVariable >= m_ClientVariables.size() )
		return;

	auto& variable = m_ClientVariables[ uiVariable ];
	variable.iPicked = iPicked >= 0 && iPicked < static_cast<int>( variable.values.size() ) ? iPicked : -1;

	//The weapon leads: a weapon id that the engine data gives a skin model draws that skin (any other id draws none), and
	//the paint list is read again for the weapon (and the skin model's name).
	if( variable.name == "weaponId" )
	{
		const int iSkin = m_EngineSkinModels.empty() ? -1 : FindEngineSkinModel( GetSelectedWeaponId() );

		if( iSkin != m_iEngineSkinModel )
			SetEngineSkinModel( iSkin );
		else
			RefillWeaponPaints();
	}
}

std::map<std::string, CStudioModelEntity::ClientValue> CStudioModelEntity::EvaluateClientVariables() const
{
	std::map<std::string, ClientValue> values;

	const char* pszLabel = "";

	if( m_pModel )
	{
		const studiohdr_t* const pHdr = m_pModel->GetStudioHeader();

		if( m_iSequence >= 0 && m_iSequence < pHdr->numseq )
			pszLabel = pHdr->GetSequence( m_iSequence )->label;
	}

	for( const auto& variable : m_ClientVariables )
	{
		ClientValue value = variable.defaultValue;

		if( variable.bRandom )
		{
			const int iRange = variable.iRandomMax - variable.iRandomMin;
			value = ClientValue();
			value.flNumber = variable.iRandomMin + ( iRange > 0 ? std::rand() % ( iRange + 1 ) : 0 );
		}
		else if( variable.iPicked >= 0 )
			value = variable.values[ variable.iPicked ].value;
		else
		{
			const auto rule = std::find_if( variable.bySequence.begin(), variable.bySequence.end(),
				[ & ]( const ClientVariable::SequenceRule& rule ) { return SequenceMatches( rule.sequence, m_iSequence, pszLabel ); } );

			if( rule != variable.bySequence.end() )
				value = rule->value;
		}

		values[ variable.name ] = value;
	}

	return values;
}

bool CStudioModelEntity::ClientSoundMatches( const ClientSound& sound, const std::map<std::string, ClientValue>& values )
{
	return ClientConditionsHold( sound.conditions, values );
}

bool CStudioModelEntity::ClientConditionsHold( const std::vector<ClientCondition>& conditions, const std::map<std::string, ClientValue>& values )
{
	for( const auto& condition : conditions )
	{
		const auto it = values.find( condition.variable );

		if( it == values.end() )
			return false;

		ClientValue value = it->second;

		if( condition.iMod != 0 && !value.bString )
			value.flNumber = static_cast<double>( static_cast<long long>( value.flNumber ) % condition.iMod );

		bool bResult;

		if( condition.op == "==" )
			bResult = value == condition.value;
		else if( condition.op == "!=" )
			bResult = !( value == condition.value );
		else if( value.bString || condition.value.bString )
			bResult = false;
		else if( condition.op == "<" )
			bResult = value.flNumber < condition.value.flNumber;
		else if( condition.op == "<=" )
			bResult = value.flNumber <= condition.value.flNumber;
		else if( condition.op == ">" )
			bResult = value.flNumber > condition.value.flNumber;
		else
			bResult = value.flNumber >= condition.value.flNumber;

		if( !bResult )
			return false;
	}

	return true;
}

void CStudioModelEntity::OnDestroy()
{
	m_ViewModelParts.clear();
	m_BodyPartUVScroll = {};

	FreeMuzzleSprites();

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

	//The muzzle flash of the last muzzle event, until it has been drawn for its 0.01 s.
	if( m_bMuzzleFlash )
	{
		if( m_bMuzzleFlashDrawn && static_cast<float>( WorldTime.GetCurrentTime() ) >= m_flMuzzleFlashEnd )
			m_bMuzzleFlash = false;
		else if( !( flags & renderer::DrawFlag::NODRAW ) )
			renderInfo.pMuzzleFlash = &m_MuzzleFlash;
	}

	//The muzzle tempents (music notes...): moved to the current time, placed and drawn by the renderer.
	UpdateSpriteTempEnts( static_cast<float>( WorldTime.GetCurrentTime() ) );

	if( !m_SpriteTempEnts.empty() && !( flags & renderer::DrawFlag::NODRAW ) )
	{
		renderInfo.pSpriteTempEnts = m_SpriteTempEnts.data();
		renderInfo.iNumSpriteTempEnts = static_cast<int>( m_SpriteTempEnts.size() );
	}

	//The attachments as drawn: the shells start there.
	renderInfo.pAttachmentOrigins = m_AttachmentOrigins.data();
	renderInfo.iMaxAttachmentOrigins = MAX_ATTACHMENT_ORIGINS;
	renderInfo.piNumAttachmentOrigins = &m_iNumAttachmentOrigins;

	UpdateSparks( static_cast<float>( WorldTime.GetCurrentTime() ) );

	if( !m_Sparks.empty() && !( flags & renderer::DrawFlag::NODRAW ) )
	{
		renderInfo.pSparks = m_Sparks.data();
		renderInfo.iNumSparks = static_cast<int>( m_Sparks.size() );
	}

	g_pStudioMdlRenderer->DrawModel( &renderInfo, flags );

	if( renderInfo.pMuzzleFlash )
		m_bMuzzleFlashDrawn = true;

	//View model parts: same origin, angles and controllers, their own model, sequence, body and skin
	//(client.dll sub_1814F0310 draws them with the view entity after the main model). Their bones are merged by name
	//onto the main model's bones (StudioMergeBones), so a part bone named like a main model bone follows it.
	for( const auto& part : m_ViewModelParts )
	{
		if( !part.bEnabled )
			continue;

		studiomdl::CModelRenderInfo partInfo = renderInfo;

		partInfo.bMergeBones = true;

		//The flash and the tempents belong to the main model's attachments.
		partInfo.pMuzzleFlash = nullptr;
		partInfo.pSpriteTempEnts = nullptr;
		partInfo.iNumSpriteTempEnts = 0;
		partInfo.pSparks = nullptr;
		partInfo.iNumSparks = 0;
		partInfo.pAttachmentOrigins = nullptr;
		partInfo.piNumAttachmentOrigins = nullptr;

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

	//Ejected shells: world tempents, placed at their attachment as drawn this frame.
	UpdateShells( static_cast<float>( WorldTime.GetCurrentTime() ) );

	if( !m_Shells.empty() && !( flags & renderer::DrawFlag::NODRAW ) )
		DrawShells( renderInfo, flags );
}

sprite::msprite_t* CStudioModelEntity::GetMuzzleSprite( const int iIndex )
{
	const auto it = m_MuzzleSprites.find( iIndex );

	if( it != m_MuzzleSprites.end() )
		return it->second;

	//Like the engine: sprites/muzzleflash%d.spr with the index + 1 (hw.dll sub_180907BF0), found with the game lookup
	//(archives or the viewer's data folder). E.g. option units 1 -> index 1 -> muzzleflash2.spr, 3 -> 0 -> muzzleflash1.spr.
	sprite::msprite_t* pSprite = nullptr;

	const std::string name = "sprites/muzzleflash" + std::to_string( iIndex + 1 ) + ".spr";
	const std::string path = filesystem::CGameArchives::Instance().ResolveGameFile( name );

	if( path.empty() || !sprite::LoadSprite( path.c_str(), pSprite ) )
	{
		Warning( "Muzzle flash sprite '%s' not found\n", name.c_str() );
		pSprite = nullptr;
	}

	m_MuzzleSprites[ iIndex ] = pSprite;

	return pSprite;
}

void CStudioModelEntity::UpdateSpriteTempEnts( const float flTime )
{
	const float flFrameTime = m_flSpriteTempEntTime < 0 ? 0.0f : std::max( 0.0f, flTime - m_flSpriteTempEntTime );

	m_flSpriteTempEntTime = flTime;

	for( auto& tempEnt : m_SpriteTempEnts )
	{
		//FTENT_SPRANIMATE: past the last frame keep the fraction with FTENT_SPRANIMATELOOP, else the tempent dies.
		if( tempEnt.bAnimate )
		{
			tempEnt.flFrame += flFrameTime * tempEnt.flFrameRate;

			if( tempEnt.flFrame >= static_cast<float>( tempEnt.pSprite->numframes ) )
			{
				tempEnt.flFrame -= static_cast<int>( tempEnt.flFrame );

				if( !tempEnt.bLoop )
					tempEnt.flDie = -1;
			}
		}

		//Placed by the renderer at the first draw; the callback moves it from there (FTENT_CLIENTCUSTOM).
		if( !tempEnt.bPlaced )
			continue;

		if( tempEnt.flRadius > 0.0f )
		{
			const float flAngle = flTime * tempEnt.flSpin + tempEnt.flPhase;

			tempEnt.vecOrigin.x = tempEnt.vecBase.x + sinf( flAngle ) * tempEnt.flRadius;
			tempEnt.vecOrigin.y = tempEnt.vecBase.y + cosf( flAngle ) * tempEnt.flRadius;
		}

		tempEnt.vecOrigin.z += flFrameTime * tempEnt.flRise;

		//Gun smoke: HUD_TempEntUpdate moves every tempent by its velocity, then runs its callback (FTENT_CLIENTCUSTOM).
		if( tempEnt.iSmokeThink != 0 )
		{
			tempEnt.vecOrigin += tempEnt.vecVelocity * flFrameTime;
			SmokeThink( tempEnt, flFrameTime );
		}

		//renderfx 5 (kRenderFxFadeSlow): the engine takes 1 off the render amount each frame it draws the tempent;
		//counted here per 1/100 s (the game's usual frame rate) so it does not depend on the viewer's.
		if( tempEnt.bFadeSlow )
			tempEnt.flAmount = std::max( 0.0f, tempEnt.flAmount - flFrameTime * 100.0f / 255.0f );
	}

	//client.dll HUD_TempEntUpdate: past its die time a tempent fades as (life * fadeSpeed + 1) * baseline renderamt,
	//which the muzzle tempents leave at 0, so they go away at once.
	m_SpriteTempEnts.erase( std::remove_if( m_SpriteTempEnts.begin(), m_SpriteTempEnts.end(),
		[ flTime ]( const studiomdl::SpriteTempEnt& tempEnt ) { return flTime > tempEnt.flDie; } ), m_SpriteTempEnts.end() );
}

void CStudioModelEntity::FreeMuzzleSprites()
{
	m_bMuzzleFlash = false;
	m_SpriteTempEnts.clear();
	m_flSpriteTempEntTime = -1;
	m_Sparks.clear();
	m_flSparkTime = -1;

	for( auto& entry : m_MuzzleSprites )
		sprite::FreeSprite( entry.second );

	m_MuzzleSprites.clear();

	ClearClientEffects();

	for( auto& entry : m_EffectSprites )
		sprite::FreeSprite( entry.second );

	m_EffectSprites.clear();
	m_ShellModels.clear();
}

namespace
{
std::string ResolveViewModelPartFile( const std::string& modelFileName, const std::string& partName );

//The engine's RandomFloat( low, high ) and RandomLong( low, high ).
float ClientRandomFloat( const float flLow, const float flHigh )
{
	return flLow + ( flHigh - flLow ) * ( static_cast<float>( std::rand() ) / ( static_cast<float>( RAND_MAX ) + 1.0f ) );
}

int ClientRandomLong( const int iLow, const int iHigh )
{
	return iHigh <= iLow ? iLow : iLow + std::rand() % ( iHigh - iLow + 1 );
}

//The sequence of a tempent model: one of the names at random, or RandomLong( min, max ); clamped to the model's.
int PickSequence( const studiohdr_t* pHdr, const int iMin, const int iMax, const std::vector<std::string>& names )
{
	if( names.empty() )
		return std::clamp( ClientRandomLong( iMin, iMax ), 0, std::max( 0, pHdr->numseq - 1 ) );

	const std::string& name = names[ ClientRandomLong( 0, static_cast<int>( names.size() ) - 1 ) ];

	for( int i = 0; i < pHdr->numseq; ++i )
	{
		if( MatchLabelPattern( name.c_str(), pHdr->GetSequence( i )->label ) )
			return i;
	}

	Warning( "Sequence '%s' not found in the effect model\n", name.c_str() );
	return 0;
}

//sv_gravity: HUD_TempEntUpdate takes the gravity the engine passes (cl_gravity), 800 by default.
constexpr float CLIENT_GRAVITY = 800.0f;

//EV_EjectBrass passes 2.0 as the tempent's life (R_TempModel: die = cl.time + life).
constexpr float SHELL_LIFE = 2.0f;

//Attach effects without a life (0) live 1e9 s (hw.dll sub_180910070).
constexpr float ATTACH_EFFECT_FOREVER = 1000000000.0f;
}

studiomdl::CStudioModel* CStudioModelEntity::GetShellModel( const std::string& name )
{
	if( const auto it = m_ShellModels.find( name ); it != m_ShellModels.end() )
		return it->second.get();

	std::unique_ptr<studiomdl::CStudioModel> pModel;

	const std::string file = m_pModel ? ResolveViewModelPartFile( m_pModel->GetFileName(), name ) : std::string();

	if( file.empty() )
		Warning( "Shell model '%s' not found\n", name.c_str() );
	else
	{
		try
		{
			pModel = studiomdl::LoadStudioModel( file.c_str() );
		}
		catch( const std::exception& e )
		{
			Warning( "Shell model '%s': %s\n", file.c_str(), e.what() );
		}
	}

	auto* const pResult = pModel.get();
	m_ShellModels[ name ] = std::move( pModel );

	return pResult;
}

sprite::msprite_t* CStudioModelEntity::GetEffectSprite( const std::string& name )
{
	if( const auto it = m_EffectSprites.find( name ); it != m_EffectSprites.end() )
		return it->second;

	sprite::msprite_t* pSprite = nullptr;

	const std::string path = filesystem::CGameArchives::Instance().ResolveGameFile( name );

	if( path.empty() || !sprite::LoadSprite( path.c_str(), pSprite ) )
	{
		Warning( "Effect sprite '%s' not found\n", name.c_str() );
		pSprite = nullptr;
	}

	m_EffectSprites[ name ] = pSprite;

	return pSprite;
}

void CStudioModelEntity::TriggerShells( const int iMuzzleEvent, const std::map<std::string, ClientValue>& values, const int iRightHand )
{
	if( !m_pModel )
		return;

	const float flTime = static_cast<float>( WorldTime.GetCurrentTime() );

	for( const auto& shell : m_ClientShells )
	{
		ClientSound test;
		test.conditions = shell.conditions;

		if( !ClientSoundMatches( test, values ) )
			continue;

		if( shell.iMuzzleEvent != 0 && shell.iMuzzleEvent != iMuzzleEvent )
			continue;

		studiomdl::CStudioModel* const pModel = GetShellModel( shell.model );

		if( !pModel )
			continue;

		ShellTempEnt tempEnt;
		tempEnt.pModel = pModel;
		tempEnt.iAttachment = shell.iAttachment;

		//EV_GetDefaultShellInfo: right * side * RandomFloat( 50, 90 ) + up * RandomFloat( 75, 175 ) + forward * RandomFloat( 25, 150 )
		//(+ half the player's velocity: none here). The side's sign comes from the handler's right offset (positive: -1)
		//and its reverse flag; the handlers pick the offset by cl_righthand == 0.
		const int iHand = iRightHand == 0 ? 0 : 1;
		const float flSide = shell.flSide[ iHand ];
		float flRight = ClientRandomFloat( 50.0f, 90.0f ) * flSide;
		float flUp = ClientRandomFloat( 75.0f, 175.0f );
		const float flForward = ClientRandomFloat( 25.0f, 150.0f );

		//"roll": the handler swapped the right / up vectors before EV_GetDefaultShellInfo (guns held sideways, e.g. the
		//infinity rapid fire): 1 = right' -up, up' right; -1 = right' up, up' -right. Only quarter turns exist.
		if( const int iRoll = shell.iRoll[ iHand ]; iRoll != 0 )
		{
			const float flOldRight = flRight;
			flRight = iRoll * flUp;
			flUp = -iRoll * flOldRight;
		}

		//View axes in the model's space: forward +X, right -Y, up +Z. Then the handler's own scale and vertical offset.
		tempEnt.vecVelocity = glm::vec3( flForward, -flRight, flUp ) * shell.flVelocityScale;
		tempEnt.vecVelocity.z += shell.flUpAdd;

		//R_TempModel: a sound type adds FTENT_ROTATE with a random angular velocity, which EV_EjectBrass multiplies by its
		//spin argument; the body is random among the model's body combinations; angles start at the view's yaw (0 here).
		tempEnt.bRotate = shell.iBounce != 0;

		if( tempEnt.bRotate )
		{
			tempEnt.vecAVelocity = glm::vec3(
				ClientRandomFloat( -512.0f, 511.0f ),
				ClientRandomFloat( -256.0f, 255.0f ),
				ClientRandomFloat( -256.0f, 255.0f ) ) * static_cast<float>( shell.iSpin );
		}

		const studiohdr_t* const pHdr = pModel->GetStudioHeader();

		int iVariations = 1;

		for( int i = 0; i < pHdr->numbodyparts; ++i )
			iVariations *= std::max( 1, pHdr->GetBodypart( i )->nummodels );

		tempEnt.iBody = ClientRandomLong( 0, iVariations - 1 );
		tempEnt.iSequence = PickSequence( pHdr, shell.iSequenceMin, shell.iSequenceMax, shell.sequenceNames );
		tempEnt.flDie = flTime + SHELL_LIFE;

		m_Shells.push_back( tempEnt );
	}
}

void CStudioModelEntity::TriggerSmoke( const int iMuzzleEvent, const std::map<std::string, ClientValue>& values )
{
	if( !m_pModel )
		return;

	const float flTime = static_cast<float>( WorldTime.GetCurrentTime() );

	for( const auto& smoke : m_ClientSmokes )
	{
		//The handlers test byte_182D1E8F8 (the gunsmoke command) before calling sub_180ED95A0.
		if( smoke.bObeyCvar && !gunsmoke.GetBool() )
			continue;

		ClientSound test;
		test.conditions = smoke.conditions;

		if( !ClientSoundMatches( test, values ) )
			continue;

		if( smoke.iMuzzleEvent != 0 && smoke.iMuzzleEvent != iMuzzleEvent )
			continue;

		//"randomScale": one RandomFloat per shot that the handler adds to its puffs' scales (usp, luger: 0.1 - 0.25).
		const float flShotScale = smoke.bRandomScale ? ClientRandomFloat( smoke.flRandomScale[ 0 ], smoke.flRandomScale[ 1 ] ) : 0.0f;

		for( const auto& puff : smoke.puffs )
		{
			//sub_180ED95A0 picks the sprite by the smoke type (fastsprites 0: the black smoke is not swapped for wall_puff1).
			std::string name;

			switch( puff.iType )
			{
			case 0:
			case 1:
				name = "sprites/black_smoke" + std::to_string( ClientRandomLong( 0, 3 ) + 1 ) + ".spr";
				break;

			case 2:
				name = "sprites/wall_puff" + std::to_string( ClientRandomLong( 0, 3 ) + 1 ) + ".spr";
				break;

			case 3:
				name = ClientRandomLong( 0, 1 ) != 0 ? "sprites/pistol_smoke1.spr" : "sprites/pistol_smoke2.spr";
				break;

			case 4:
				name = "sprites/rifle_smoke" + std::to_string( ClientRandomLong( 0, 2 ) + 1 ) + ".spr";
				break;

			default:
				continue;	//No sprite in the game either (an uninitialized index).
			}

			sprite::msprite_t* const pSprite = GetEffectSprite( name );

			if( !pSprite || pSprite->numframes <= 0 )
				continue;

			studiomdl::SpriteTempEnt tempEnt;
			tempEnt.pSprite = pSprite;
			tempEnt.iAttachment = smoke.iAttachment;

			//R_DefaultSprite: plays the frames once (FTENT_SPRANIMATE), dies after numframes / framerate (10 when 0).
			tempEnt.bAnimate = true;
			tempEnt.bLoop = false;
			tempEnt.flFrameRate = puff.flFrameRate > 0 ? puff.flFrameRate : 10.0f;
			tempEnt.flDie = flTime + static_cast<float>( pSprite->numframes ) / tempEnt.flFrameRate;

			const float flScale = flShotScale + puff.flScale;
			tempEnt.flScale = flScale + ClientRandomFloat( 0.0f, flScale * 0.5f );
			tempEnt.vecPlaceOffset = glm::vec3( smoke.flForward, 0, 0 );
			tempEnt.vecColor = puff.vecColor / 255.0f;

			//Velocity = the view's forward (+X here) * (speed + RandomLong(0,5) when not 0) + the base velocity * (0.9, 0.9, 0.5).
			//The base is the player's velocity (0 here), plus forward * "forwardVelocity" for some handlers (the musket);
			//the forward is level here, so only its 0.9 applies.
			const int iSpeed = puff.iSpeed != 0 ? puff.iSpeed + ClientRandomLong( 0, 5 ) : 0;
			tempEnt.vecVelocity = glm::vec3( static_cast<float>( iSpeed ) + puff.flForwardVelocity * 0.9f, 0, 0 );

			if( puff.iType <= 1 )
			{
				//Render mode 4 (fastsprites 0), amount 200; grows up to 1 (type 1) or 9 (type 0) and fades to 75.
				tempEnt.bAlpha = true;
				tempEnt.flAmount = 200.0f / 255.0f;
				tempEnt.iSmokeThink = 3;
				tempEnt.flScaleMax = puff.iType == 1 ? 1.0f : 9.0f;
			}
			else
			{
				//Render mode 5 (additive), amount 150, renderfx 5; rises and slows down, with the wind if asked.
				tempEnt.bAlpha = false;
				tempEnt.flAmount = 150.0f / 255.0f;
				tempEnt.bFadeSlow = true;
				tempEnt.iSmokeThink = puff.bWind ? 2 : 1;
			}

			m_SpriteTempEnts.push_back( tempEnt );
		}
	}
}

void CStudioModelEntity::SmokeThink( studiomdl::SpriteTempEnt& tempEnt, const float flFrameTime )
{
	//The callbacks count time in 1/100 s steps of at most 0.1 s.
	const float flTicks = flFrameTime > 0.0f ? std::min( 0.1f, flFrameTime ) / 0.0099999998f : 0.0f;

	if( tempEnt.iSmokeThink == 3 )
	{
		//sub_180EE1A60: while the amount is 75 or more, take 1 off with chance ticks / 10; grow by 1.025^ticks up to the max.
		if( tempEnt.flAmount * 255.0f + 0.5f >= 75.0f && flTicks * 0.1f > ClientRandomFloat( 0.0f, 1.0f ) )
			tempEnt.flAmount -= 1.0f / 255.0f;

		if( tempEnt.flScaleMax > tempEnt.flScale )
			tempEnt.flScale *= powf( 1.025f, flTicks );

		return;
	}

	//sub_180EE1680 / sub_180EE1770: after frame 7 the speed drops by 0.97^ticks and the puff rises (0.7 per tick, up to 70).
	if( tempEnt.flFrame > 7.0f )
	{
		const float flDamp = powf( 0.97f, flTicks );
		tempEnt.vecVelocity *= flDamp;
		tempEnt.vecVelocity.z = std::min( 70.0f, tempEnt.vecVelocity.z + flTicks * 0.7f );
	}

	if( tempEnt.iSmokeThink != 2 || tempEnt.flFrame <= 6.0f )
		return;

	//sub_180EE1770: a shared wind per axis speeds up by 0.075 per tick (up to 5) and pushes the puff its way;
	//past speed 3 it turns around with chance 1 - (1/1.1)^ticks.
	for( int i = 0; i < 2; ++i )
	{
		m_flSmokeWind[ i ] = std::min( 5.0f, m_flSmokeWind[ i ] + flTicks * 0.075f );
		tempEnt.vecVelocity[ i ] += ( m_iSmokeWindDir[ i ] == 1 ? 1.0f : -1.0f ) * m_flSmokeWind[ i ] * flTicks;
	}

	const float flTurn = 1.0f - powf( 0.90909094f, flTicks );

	//The game tests y before x.
	for( int i = 1; i >= 0; --i )
	{
		if( flTurn > ClientRandomFloat( 0.0f, 1.0f ) && m_flSmokeWind[ i ] > 3.0f )
		{
			m_flSmokeWind[ i ] = 0;
			m_iSmokeWindDir[ i ] = 1 - m_iSmokeWindDir[ i ];
		}
	}
}

void CStudioModelEntity::UpdateShells( const float flTime )
{
	const float flFrameTime = m_flShellTime < 0 ? 0.0f : std::max( 0.0f, flTime - m_flShellTime );

	m_flShellTime = flTime;

	//Placed at the attachment as drawn this frame, in the space after the model's scale (mirrored by cl_righthand).
	const glm::vec3& vecScale = GetScale();

	for( auto& shell : m_Shells )
	{
		if( shell.bPlaced )
			continue;

		if( shell.iAttachment < 0 || shell.iAttachment >= m_iNumAttachmentOrigins )
		{
			shell.flDie = -1;
			continue;
		}

		shell.vecOrigin = m_AttachmentOrigins[ shell.iAttachment ] * vecScale;
		shell.bPlaced = true;
	}

	//HUD_TempEntUpdate: move by the velocity, turn by the angular velocity (FTENT_ROTATE), then FTENT_GRAVITY takes
	//gravity * frametime off the vertical speed. No world to collide with here.
	for( auto& shell : m_Shells )
	{
		if( !shell.bPlaced )
			continue;

		shell.vecOrigin += shell.vecVelocity * flFrameTime;

		if( shell.bRotate )
			shell.vecAngles += shell.vecAVelocity * flFrameTime;

		if( !shell.bView )
			shell.vecVelocity.z -= CLIENT_GRAVITY * flFrameTime;
	}

	m_Shells.erase( std::remove_if( m_Shells.begin(), m_Shells.end(),
		[ flTime ]( const ShellTempEnt& shell ) { return flTime > shell.flDie; } ), m_Shells.end() );
}

void CStudioModelEntity::DrawShells( const studiomdl::CModelRenderInfo& baseInfo, const renderer::DrawFlags_t flags )
{
	const glm::vec3& vecScale = baseInfo.vecScale;

	if( vecScale.x == 0 || vecScale.y == 0 || vecScale.z == 0 )
		return;

	for( auto& shell : m_Shells )
	{
		if( !shell.bPlaced || !shell.pModel )
			continue;

		//Drawn in the view model's frame: undo its scale (and mirror), so the shell is a world model at its own size.
		//A view effect (attach model) follows cl_righthand: only the size is undone, the mirror stays.
		glm::mat4 local = glm::scale( glm::mat4( 1.0f ), shell.bView ? 1.0f / glm::abs( vecScale ) : 1.0f / vecScale );
		local = glm::translate( local, shell.vecOrigin );
		local = glm::rotate( local, glm::radians( shell.vecAngles[ 1 ] ), glm::vec3( 0, 0, 1 ) );
		local = glm::rotate( local, glm::radians( shell.vecAngles[ 0 ] ), glm::vec3( 0, 1, 0 ) );
		local = glm::rotate( local, glm::radians( shell.vecAngles[ 2 ] ), glm::vec3( 1, 0, 0 ) );

		studiomdl::CModelRenderInfo info;
		info.vecOrigin = baseInfo.vecOrigin;
		info.vecAngles = baseInfo.vecAngles;
		info.vecScale = baseInfo.vecScale;
		info.pModel = shell.pModel;
		info.flTransparency = baseInfo.flTransparency;
		info.iSequence = shell.iSequence;
		info.flFrame = 0;

		if( shell.bView )
			info.flFrame = GetShellFrame( shell );

		info.iBodygroup = shell.iBody;
		info.iSkin = 0;
		info.pLocalTransform = &local;

		//The flash of the model's own muzzle events (at its own attachment), drawn for at least one frame.
		if( shell.bMuzzleFlash )
		{
			if( shell.bMuzzleFlashDrawn && static_cast<float>( WorldTime.GetCurrentTime() ) >= shell.flMuzzleFlashEnd )
				shell.bMuzzleFlash = false;
			else if( !( flags & renderer::DrawFlag::NODRAW ) )
				info.pMuzzleFlash = &shell.muzzleFlash;
		}

		g_pStudioMdlRenderer->DrawModel( &info, flags & ~renderer::DrawFlag::WIREFRAME_OVERLAY );

		if( info.pMuzzleFlash )
			shell.bMuzzleFlashDrawn = true;
	}
}

bool CStudioModelEntity::IsShotMuzzleEvent( const CAnimEvent& event ) const
{
	if( m_ShotSkipEvents.empty() )
		return true;

	const char* pszLabel = "";

	if( m_pModel && event.iSequence >= 0 && event.iSequence < m_pModel->GetStudioHeader()->numseq )
		pszLabel = m_pModel->GetStudioHeader()->GetSequence( event.iSequence )->label;

	return std::none_of( m_ShotSkipEvents.begin(), m_ShotSkipEvents.end(), [ & ]( const ShotSkipEvent& skip )
		{
			if( skip.iEvent != event.iIndex )
				return false;

			return SequenceMatches( skip.sequence, event.iSequence, pszLabel );
		} );
}

float CStudioModelEntity::GetShellFrame( const ShellTempEnt& shell ) const
{
	const studiohdr_t* const pHdr = shell.pModel->GetStudioHeader();

	if( shell.iSequence < 0 || shell.iSequence >= pHdr->numseq )
		return 0.0f;

	const mstudioseqdesc_t* const pSeq = pHdr->GetSequence( shell.iSequence );
	const float flElapsed = m_flViewEffectClock - shell.flStart;
	const float flLast = static_cast<float>( std::max( 0, pSeq->numframes - 1 ) );
	const float flFrame = std::max( 0.0f, flElapsed * pSeq->fps * shell.flFrameRate );

	//A looping sequence (an idle) keeps playing, as the engine animates a model entity.
	if( ( pSeq->flags & STUDIO_LOOPING ) && flLast > 0.0f )
		return flFrame - static_cast<int>( flFrame / flLast ) * flLast;

	return std::min( flFrame, flLast );
}

void CStudioModelEntity::DispatchShellEvents()
{
	for( auto& shell : m_Shells )
	{
		if( !shell.bView || !shell.pModel )
			continue;

		const studiohdr_t* const pHdr = shell.pModel->GetStudioHeader();

		if( shell.iSequence < 0 || shell.iSequence >= pHdr->numseq )
			continue;

		const mstudioseqdesc_t* const pSeq = pHdr->GetSequence( shell.iSequence );
		const float flFrame = GetShellFrame( shell );
		const float flFrom = shell.flLastFrame < 0 ? 0.0f : shell.flLastFrame;
		const bool bWrapped = flFrame < flFrom;

		shell.flLastFrame = flFrame;

		const mstudioevent_t* const pEvents = reinterpret_cast<const mstudioevent_t*>( reinterpret_cast<const byte*>( pHdr ) + pSeq->eventindex );

		for( int i = 0; i < pSeq->numevents; ++i )
		{
			const float flEventFrame = static_cast<float>( pEvents[ i ].frame );

			//From the last dispatch up to this frame; a looping animation that went round also takes the start.
			const bool bFire = bWrapped ? ( flEventFrame >= flFrom || flEventFrame < flFrame )
										: ( flEventFrame >= flFrom && flEventFrame < flFrame );

			if( !bFire || pEvents[ i ].event < EVENT_CLIENT )
				continue;

			CAnimEvent event;
			event.iEvent = pEvents[ i ].event;
			event.iFrame = pEvents[ i ].frame;
			event.pszOptions = pEvents[ i ].options;

			if( IsMuzzleEvent( event.iEvent ) )
			{
				if( !IsEffectEvent( event.iEvent, event.pszOptions ) )
					TriggerMuzzleFlash( event.iEvent, event.pszOptions, true, &shell );
			}
			else
				HandleShellSoundEvent( event );
		}
	}
}

bool CStudioModelEntity::CheckShotSequence()
{
	if( !m_pModel || m_ShotSequences.empty() )
		return false;

	const int iSequence = GetSequence();

	//As the sequence effects: a new sequence, or the same one starting over (its frame went back).
	const bool bStarted = iSequence != m_iShotSequence || m_flFrame < m_flShotFrame;

	m_iShotSequence = iSequence;
	m_flShotFrame = m_flFrame;

	const studiohdr_t* const pHdr = m_pModel->GetStudioHeader();

	if( !bStarted || iSequence < 0 || iSequence >= pHdr->numseq )
		return false;

	const char* const pszLabel = pHdr->GetSequence( iSequence )->label;

	m_bShotForceFlash = false;

	for( size_t i = 0; i < m_ShotSequences.size(); ++i )
	{
		if( SequenceMatches( m_ShotSequences[ i ], iSequence, pszLabel ) )
		{
			m_bShotForceFlash = i < m_ShotForceFlash.size() && m_ShotForceFlash[ i ];
			return true;
		}
	}

	return false;
}

bool CStudioModelEntity::FindFirstMuzzleEvent( int& iEvent, const char*& pszOptions ) const
{
	if( !m_pModel )
		return false;

	const studiohdr_t* const pHdr = m_pModel->GetStudioHeader();

	for( int iSeq = 0; iSeq < pHdr->numseq; ++iSeq )
	{
		const mstudioseqdesc_t* const pSeq = pHdr->GetSequence( iSeq );
		const mstudioevent_t* pEvent = reinterpret_cast<const mstudioevent_t*>( reinterpret_cast<const byte*>( pHdr ) + pSeq->eventindex );

		for( int i = 0; i < pSeq->numevents; ++i, ++pEvent )
		{
			if( IsMuzzleEvent( pEvent->event ) )
			{
				iEvent = pEvent->event;
				pszOptions = pEvent->options;
				return true;
			}
		}
	}

	return false;
}

bool CStudioModelEntity::CheckEmptySequence()
{
	if( !m_pModel || m_EmptySequences.empty() )
		return false;

	const int iSequence = GetSequence();

	const bool bStarted = iSequence != m_iEmptySequence || m_flFrame < m_flEmptyFrame;

	m_iEmptySequence = iSequence;
	m_flEmptyFrame = m_flFrame;

	const studiohdr_t* const pHdr = m_pModel->GetStudioHeader();

	if( !bStarted || iSequence < 0 || iSequence >= pHdr->numseq )
		return false;

	const char* const pszLabel = pHdr->GetSequence( iSequence )->label;

	return std::any_of( m_EmptySequences.begin(), m_EmptySequences.end(),
		[ & ]( const SequenceSpec& spec ) { return SequenceMatches( spec, iSequence, pszLabel ); } );
}

void CStudioModelEntity::UpdateSequenceEffects( const int iRightHand )
{
	if( !m_pModel || m_SequenceEffects.empty() )
		return;

	const int iSequence = GetSequence();

	//The same sequence starting over (its frame went back) stands for the game sending the animation again.
	const bool bNewSequence = iSequence != m_iEffectSequence;
	const bool bStartedOver = !bNewSequence && m_flFrame < m_flEffectFrame;

	m_flEffectFrame = m_flFrame;

	//A Misc pick changed on the current sequence: the game's think sends an attached model again when its state changes
	//(CBloodHunter, sub_18084AF30), so only those steps run again.
	std::vector<int> picks;
	picks.reserve( m_ClientVariables.size() );

	for( const auto& variable : m_ClientVariables )
		picks.push_back( variable.iPicked );

	const bool bPicksChanged = !bNewSequence && !bStartedOver && picks != m_EffectPicks;
	m_EffectPicks = std::move( picks );

	if( !bNewSequence && !bStartedOver && !bPicksChanged )
		return;

	m_iEffectSequence = iSequence;

	const studiohdr_t* const pHdr = m_pModel->GetStudioHeader();

	if( iSequence < 0 || iSequence >= pHdr->numseq )
		return;

	const char* const pszLabel = pHdr->GetSequence( iSequence )->label;

	//"when" tests (entry and step) use the variables' values at this moment: picks, by-sequence rules, a fresh random
	//roll; evaluated once, only if some entry or step of a matching entry has a test.
	std::map<std::string, ClientValue> values;
	bool bHaveValues = false;

	const auto holds = [ & ]( const std::vector<ClientCondition>& conditions )
	{
		if( conditions.empty() )
			return true;

		if( !bHaveValues )
		{
			values = EvaluateClientVariables();
			bHaveValues = true;
		}

		return ClientConditionsHold( conditions, values );
	};

	for( const auto& effect : m_SequenceEffects )
	{
		if( bStartedOver && !effect.bEveryLoop )
			continue;

		if( bPicksChanged && std::none_of( effect.steps.begin(), effect.steps.end(),
			[]( const ClientEffectStep& step ) { return step.type == ClientEffectStep::Type::AttachModel; } ) )
			continue;

		if( std::none_of( effect.sequencePatterns.begin(), effect.sequencePatterns.end(),
			[ & ]( const SequenceSpec& spec ) { return SequenceMatches( spec, iSequence, pszLabel ); } ) )
			continue;

		if( !holds( effect.conditions ) )
			continue;

		for( const auto& step : effect.steps )
		{
			if( bPicksChanged && step.type != ClientEffectStep::Type::AttachModel )
				continue;

			if( holds( step.conditions ) )
				RunEffectStep( step, iRightHand );
		}
	}
}

void CStudioModelEntity::RunEffectStep( const ClientEffectStep& step, const int iRightHand )
{
	const float flTime = static_cast<float>( WorldTime.GetCurrentTime() );

	const auto removeAttachEffects = [ this ]( const bool bAll )
	{
		m_SpriteTempEnts.erase( std::remove_if( m_SpriteTempEnts.begin(), m_SpriteTempEnts.end(),
			[ bAll ]( const studiomdl::SpriteTempEnt& tempEnt ) { return tempEnt.bAttachEffect && ( bAll || !tempEnt.bPersistent ); } ),
			m_SpriteTempEnts.end() );
	};

	switch( step.type )
	{
	case ClientEffectStep::Type::Attach:
		{
			const std::string& name = ( iRightHand == 0 && !step.leftHandSprite.empty() ) ? step.leftHandSprite : step.sprite;

			if( step.bSkipIfLast && name == m_LastSkipSprite )
				break;

			sprite::msprite_t* const pSprite = GetEffectSprite( name );

			if( !pSprite || pSprite->numframes <= 0 )
				break;

			if( step.bSkipIfLast )
				m_LastSkipSprite = name;

			//hw.dll sub_180910070, type 0: without flag 4 the entity's attach effects go first, except flag 0x10 ones.
			if( !( step.iFlags & 0x4 ) )
				removeAttachEffects( false );

			//Flag 1: the one attachment; else one tempent per attachment below the number.
			int iFirst = step.iAttachment;
			int iEnd = step.iAttachment + 1;

			if( !( step.iFlags & 0x1 ) )
			{
				iFirst = 0;
				iEnd = step.iAttachment;
			}

			for( int i = iFirst; i < iEnd; ++i )
			{
				studiomdl::SpriteTempEnt tempEnt;

				tempEnt.pSprite = pSprite;
				tempEnt.iAttachment = i;
				tempEnt.iFollowAttachment = i;
				tempEnt.flScale = step.flScale;
				tempEnt.flFrame = ( step.iFlags & 0x40 ) ? static_cast<float>( std::rand() % pSprite->numframes ) : 0.0f;
				tempEnt.flFrameRate = step.flFrameRate;
				tempEnt.bAnimate = true;
				tempEnt.bLoop = !( step.iFlags & 0x20 );
				tempEnt.bAlpha = ( step.iFlags & 0x80 ) != 0;
				tempEnt.flAmount = 250.0f / 255.0f;
				tempEnt.flDie = flTime + ( step.flLife > 0 ? step.flLife : ATTACH_EFFECT_FOREVER );
				tempEnt.bAttachEffect = true;
				tempEnt.bPersistent = ( step.iFlags & 0x10 ) != 0;

				m_SpriteTempEnts.push_back( tempEnt );
			}

			break;
		}

	case ClientEffectStep::Type::AttachModel:
		{
			//hw.dll sub_180910070 case 1: the entity's non-persistent attach effects (sprites and earlier models) go first,
			//then a model entity at the view origin with the view's angles plays the sequence; nothing moves it.
			removeAttachEffects( false );
			m_Shells.erase( std::remove_if( m_Shells.begin(), m_Shells.end(),
				[]( const ShellTempEnt& shell ) { return shell.bView; } ), m_Shells.end() );

			studiomdl::CStudioModel* const pModel = GetShellModel( step.sprite );

			if( !pModel )
				break;

			const studiohdr_t* const pHdr = pModel->GetStudioHeader();

			ShellTempEnt tempEnt;
			tempEnt.pModel = pModel;
			tempEnt.bView = true;
			tempEnt.bPlaced = true;
			tempEnt.iSequence = PickSequence( pHdr, step.iSequenceMin, step.iSequenceMax, step.sequenceNames );
			tempEnt.flStart = m_flViewEffectClock;
			tempEnt.flFrameRate = step.flFrameRate;
			tempEnt.flDie = flTime + ( step.flLife > 0 ? step.flLife : ATTACH_EFFECT_FOREVER );

			m_Shells.push_back( tempEnt );
			break;
		}

	case ClientEffectStep::Type::Remove:
		removeAttachEffects( step.bRemoveAll );
		//The remove call (+1680 command 1) also clears the attached model entity.
		m_Shells.erase( std::remove_if( m_Shells.begin(), m_Shells.end(),
			[]( const ShellTempEnt& shell ) { return shell.bView; } ), m_Shells.end() );
		break;

	case ClientEffectStep::Type::LoopSound:
		{
			if( step.bContinue && m_LoopSample == step.sample && m_flLoopNext > 0 )
				break;

			//sub_180F55D10 stores the sample, interval and repeat flag; then vfunc +1192 stops the stored sample (the new
			//one: an earlier sample plays on to its end) and +1176 sets the next play time to now.
			m_LoopSample = step.sample;
			m_flLoopInterval = step.flInterval;
			m_bLoopRepeat = step.bRepeat;
			m_iLoopChannel = step.iChannel;
			m_flLoopVolume = step.flVolume;
			m_iLoopPitchMin = step.iPitchMin;
			m_iLoopPitchMax = std::max( step.iPitchMin, step.iPitchMax );

			StopClientSample( m_LoopSample, m_iLoopChannel );

			m_bLoopPlayed = false;
			m_flLoopNext = flTime;
			break;
		}

	case ClientEffectStep::Type::StopSound:
		{
			if( !step.samples.empty() )
			{
				for( const auto& sample : step.samples )
					StopClientSample( sample, step.iChannel );

				break;
			}

			if( !m_LoopSample.empty() && m_flLoopNext > 0 )
				StopClientSample( m_LoopSample, m_iLoopChannel );

			m_flLoopNext = -1;
			m_bLoopPlayed = false;
			break;
		}

	case ClientEffectStep::Type::Sound:
		{
			if( step.samples.empty() )
				break;

			const std::string& sample = step.samples[ std::rand() % step.samples.size() ];
			const int iPitchMax = std::max( step.iPitchMin, step.iPitchMax );
			const int iPitch = step.iPitchMin + ( iPitchMax > step.iPitchMin ? std::rand() % ( iPitchMax - step.iPitchMin + 1 ) : 0 );

			PlayClientSample( sample, step.flVolume, iPitch, step.iChannel );
			break;
		}
	}
}

CStudioModelEntity::LoopSoundPlay CStudioModelEntity::UpdateLoopSound( const float flTime )
{
	if( m_LoopSample.empty() || m_flLoopNext <= 0 || ( !m_bLoopRepeat && m_bLoopPlayed ) || flTime < m_flLoopNext )
		return {};

	m_flLoopNext = flTime + m_flLoopInterval;
	m_bLoopPlayed = true;

	LoopSoundPlay play;
	play.sample = m_LoopSample;
	play.flVolume = m_flLoopVolume;
	play.iPitch = m_iLoopPitchMin + ( m_iLoopPitchMax > m_iLoopPitchMin ? std::rand() % ( m_iLoopPitchMax - m_iLoopPitchMin + 1 ) : 0 );
	play.iChannel = m_iLoopChannel;

	return play;
}

void CStudioModelEntity::ClearClientEffects()
{
	if( !m_LoopSample.empty() && m_flLoopNext > 0 )
		StopClientSample( m_LoopSample, m_iLoopChannel );

	m_LoopSample.clear();
	m_flLoopNext = -1;
	m_bLoopPlayed = false;

	m_Shells.clear();
	m_flShellTime = -1;
	m_iNumAttachmentOrigins = 0;

	m_iEffectSequence = -1;
	m_LastSkipSprite.clear();

	m_SpriteTempEnts.erase( std::remove_if( m_SpriteTempEnts.begin(), m_SpriteTempEnts.end(),
		[]( const studiomdl::SpriteTempEnt& tempEnt ) { return tempEnt.bAttachEffect; } ), m_SpriteTempEnts.end() );
}

void CStudioModelEntity::TriggerMuzzleFlash( const int iEvent, const char* const pszOptions, const bool bViewModel, ShellTempEnt* const pShell )
{
	if( !IsMuzzleEvent( iEvent ) )
		return;

	//Weapons the client ignores this event for (HUD_StudioEvent: ids 221/277/391/508/614 drop 5001).
	if( std::find( m_MuzzleSkipEvents.begin(), m_MuzzleSkipEvents.end(), iEvent ) != m_MuzzleSkipEvents.end() )
		return;

	//client.dll HUD_StudioEvent: atoi( option ), + 10000 for the view entity, + the per weapon id offset.
	int iOption = atoi( pszOptions ? pszOptions : "" ) + ( bViewModel ? 10000 : 0 );

	if( !m_MuzzleOptionAdds.empty() )
	{
		const auto values = EvaluateClientVariables();

		for( const auto& add : m_MuzzleOptionAdds )
		{
			ClientSound test;
			test.conditions = add.conditions;

			if( ClientSoundMatches( test, values ) )
			{
				iOption += add.iAdd;
				break;
			}
		}
	}

	const int iAttachment = ( iEvent - 5000 ) / 10;

	//hw.dll sub_18090BC50: option = ... hundred-thousands, [+10000 view model], thousands (style), hundreds, tens, units.
	//Sprite = units + 10 * hundred-thousands (3 -> 0, above 3 -> one less), scale = tens / 10 (0 = 0.5), hundreds digit 1 = no roll.
	//View model styles 1-4 make a moving tempent (UpdateSpriteTempEnts); any other style draws the plain flash
	//(style 9 takes the tens digit itself as the scale).
	const int iHundredThousands = iOption / 100000;
	int iRest = iOption % 100000;
	bool bViewModelOption = false;	//What the engine reads from the option, not the caller's flag.

	if( iRest >= 10000 )
	{
		iRest -= 10000;
		bViewModelOption = true;
	}

	const int iStyle = iRest / 1000;
	const int iHundreds = ( iRest % 1000 ) / 100;
	const int iTens = ( iRest % 100 ) / 10;

	int iSprite = ( iRest % 10 ) + 10 * iHundredThousands;

	if( iSprite == 3 )
		iSprite = 0;
	else if( iSprite > 3 )
		--iSprite;

	sprite::msprite_t* const pSprite = GetMuzzleSprite( iSprite );

	if( !pSprite || pSprite->numframes <= 0 )
		return;

	float flScale = iTens == 0 ? 0.5f : iTens * 0.1f;

	if( iStyle == 9 )
		flScale = static_cast<float>( iTens );

	const float flRoll = iHundreds == 1 ? 0.0f : static_cast<float>( std::rand() % ( ( iSprite != 0 ? 359 : 20 ) + 1 ) );

	if( bViewModelOption && iStyle >= 1 && iStyle <= 4 )
	{
		//The moving tempents belong to the weapon's model.
		if( pShell )
			return;

		//Styles 1 and 4 spawn on every fifth call only: one counter for both (hw.dll dword_181BCEE20).
		static int s_iCircleCounter = 0;

		if( iStyle == 1 || iStyle == 4 )
		{
			if( ++s_iCircleCounter % 5 != 0 )
				return;
		}

		//The tempent's die time, motion (+80/+84/+88, the callback's parameters) and frame rate (curstate +944), by style.
		studiomdl::SpriteTempEnt tempEnt;

		tempEnt.pSprite = pSprite;
		tempEnt.iAttachment = iAttachment;
		tempEnt.flScale = iStyle == 4 ? 0.05f : flScale;
		tempEnt.flRoll = flRoll;
		tempEnt.iStyle = iStyle;
		tempEnt.flFrame = iStyle == 3 ? 0.0f : static_cast<float>( std::rand() % pSprite->numframes );
		tempEnt.flFrameRate = iStyle == 3 ? 20.0f : 23.0f;

		const float flTime = static_cast<float>( WorldTime.GetCurrentTime() );

		switch( iStyle )
		{
		case 1:
		case 4:
			//sub_180911120: circles its spawn point (phase from the tempent's address: random here) and rises.
			tempEnt.flDie = flTime + 1.0f;
			tempEnt.flRadius = iStyle == 1 ? 10.0f : 5.0f;
			tempEnt.flSpin = 5.0f;
			tempEnt.flPhase = static_cast<float>( std::rand() % 6283 ) / 1000.0f;
			tempEnt.flRise = 25.0f;
			break;

		case 2:
			//sub_1809111E0: rises.
			tempEnt.flDie = flTime + 0.8f;
			tempEnt.flRise = 15.0f;
			break;

		default:
			//No callback: stays where it was spawned.
			tempEnt.flDie = flTime + 0.5f;
			break;
		}

		m_SpriteTempEnts.push_back( tempEnt );
		return;
	}

	if( pShell )
	{
		pShell->muzzleFlash.pSprite = pSprite;
		pShell->muzzleFlash.iAttachment = iAttachment;
		pShell->muzzleFlash.flScale = flScale;
		pShell->muzzleFlash.iFrame = std::rand() % pSprite->numframes;
		pShell->muzzleFlash.flRoll = flRoll;
		pShell->bMuzzleFlash = true;
		pShell->bMuzzleFlashDrawn = false;
		pShell->flMuzzleFlashEnd = static_cast<float>( WorldTime.GetCurrentTime() ) + 0.01f;
		return;
	}

	m_MuzzleFlash.pSprite = pSprite;
	m_MuzzleFlash.iAttachment = iAttachment;
	m_MuzzleFlash.flScale = flScale;
	m_MuzzleFlash.iFrame = std::rand() % pSprite->numframes;
	m_MuzzleFlash.flRoll = flRoll;

	m_bMuzzleFlash = true;
	m_bMuzzleFlashDrawn = false;
	m_flMuzzleFlashEnd = static_cast<float>( WorldTime.GetCurrentTime() ) + 0.01f;
}

void CStudioModelEntity::TriggerEffectEvent( const int iEvent, const char* const pszOptions )
{
	if( !IsEffectEvent( iEvent, pszOptions ) )
		return;

	const CEffectEventInfo info = ParseEffectEvent( pszOptions );

	//hw.dll keeps 1024 muzzle flash sprites (qword_1848A3920); I is the file number, the slot is I - 1.
	if( info.iSprite < 1 || info.iSprite > 1024 )
		return;

	sprite::msprite_t* const pSprite = GetMuzzleSprite( info.iSprite - 1 );

	if( !pSprite || pSprite->numframes <= 0 )
		return;

	studiomdl::SpriteTempEnt tempEnt;

	tempEnt.pSprite = pSprite;
	//client.dll HUD_StudioEvent: spawned at the entity's attachment (event - 5000) / 10.
	tempEnt.iAttachment = ( iEvent - 5000 ) / 10;
	tempEnt.iFollowAttachment = info.iFollowAttachment;
	tempEnt.flScale = info.flScale;
	tempEnt.flFrame = info.bRandomFrame ? static_cast<float>( std::rand() % pSprite->numframes ) : 0.0f;
	tempEnt.flFrameRate = static_cast<float>( info.iFrameRate );
	tempEnt.bAnimate = info.bAnimate;
	tempEnt.bLoop = info.bLoop;
	tempEnt.bAlpha = info.bAlpha;
	tempEnt.bOnTop = info.bOnTop;

	if( info.iRoll == 1 )
		tempEnt.flRoll = static_cast<float>( std::rand() % 21 );
	else if( info.iRoll == 2 )
		tempEnt.flRoll = static_cast<float>( std::rand() % 360 );

	//An animation played once with a life of 998 s or more lives as long as its frames take.
	float flLife = info.flLife;

	if( info.bAnimate && !info.bLoop && flLife >= 998.0f && info.iFrameRate != 0 )
		flLife = static_cast<float>( pSprite->numframes ) / static_cast<float>( info.iFrameRate );

	tempEnt.flDie = static_cast<float>( WorldTime.GetCurrentTime() ) + flLife;

	m_SpriteTempEnts.push_back( tempEnt );
}

void CStudioModelEntity::TriggerSparkEvent( const int iEvent, const char* const pszOptions )
{
	//hw.dll sub_18090CFF0( origin, count, -100, 100, 0 ) -> sub_1809A1940: "count" particles of colour 5, one random velocity
	//component per axis between -100 and 100. Their life and gravity come from engine tables not decoded: about a second here.
	const int iCount = std::clamp( atoi( pszOptions ? pszOptions : "" ), 0, 64 );
	const float flNow = static_cast<float>( WorldTime.GetCurrentTime() );

	auto random = []( const float flMin, const float flMax )
	{
		return flMin + ( flMax - flMin ) * static_cast<float>( std::rand() ) / static_cast<float>( RAND_MAX );
	};

	for( int i = 0; i < iCount; ++i )
	{
		studiomdl::SparkParticle spark;

		//client.dll: attachment slot (event - 5000) / 10, 0 for 5002.
		spark.iAttachment = ( iEvent - 5000 ) / 10;
		spark.vecVelocity = glm::vec3( random( -100, 100 ), random( -100, 100 ), random( -100, 100 ) );
		spark.flDie = flNow + random( 0.5f, 1.0f );

		m_Sparks.push_back( spark );
	}
}

void CStudioModelEntity::UpdateSparks( const float flTime )
{
	const float flFrameTime = m_flSparkTime < 0 ? 0.0f : std::max( 0.0f, flTime - m_flSparkTime );

	m_flSparkTime = flTime;

	for( auto& spark : m_Sparks )
	{
		if( !spark.bPlaced )
			continue;

		spark.vecVelocity.z -= 400.0f * flFrameTime;
		spark.vecOrigin += spark.vecVelocity * flFrameTime;
	}

	m_Sparks.erase( std::remove_if( m_Sparks.begin(), m_Sparks.end(),
		[ flTime ]( const studiomdl::SparkParticle& spark ) { return flTime > spark.flDie; } ), m_Sparks.end() );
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
	const float flElapsed = std::max( 0.0f, m_flViewEffectClock - part.flStartTime );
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
			state.iSequence = sequence.AsInt();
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
	m_ClientSounds.clear();
	m_ClientVariables.clear();
	m_bBuiltInWeaponIdVariable = false;
	m_MuzzleOptionAdds.clear();
	m_MuzzleSkipEvents.clear();
	m_ShotSkipEvents.clear();
	m_ShotSequences.clear();
	m_ShotForceFlash.clear();
	m_bShotForceFlash = false;
	m_iShotSequence = -1;
	m_EmptySequences.clear();
	m_iEmptySequence = -1;
	m_ClientShells.clear();
	m_ClientSmokes.clear();
	m_SequenceEffects.clear();
	ClearClientEffects();
	m_bMuzzleFlash = false;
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

	if( !CheckDataType( root, DataType::Client, jsonFile ) )
		return;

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

	//The muzzle events and their flashes come from the mdl (event 5001 + 10 * attachment, the option); the json only
	//has what client.dll HUD_StudioEvent changes for the weapon id: "muzzleSkipEvents": [ 5001 ] and
	//"muzzleOptionAdd": 900003 or [ { "when": { ... }, "add": 600002 }, { "add": 200008 } ] (first match).
	if( root.HasKey( "muzzleSkipEvents" ) && root.Get( "muzzleSkipEvents" ).IsArray() )
	{
		for( const auto& item : root.Get( "muzzleSkipEvents" ).AsArray() )
			m_MuzzleSkipEvents.push_back( item.AsInt() );
	}

	//"shotSkipEvents": [ { "sequence": 3, "event": 1 } ]: those muzzle events (sequence index or name, event index in that
	//sequence's list) only flash; they are no shot (no fire sound, no shell, no smoke).
	if( root.HasKey( "shotSkipEvents" ) && root.Get( "shotSkipEvents" ).IsArray() )
	{
		for( const auto& item : root.Get( "shotSkipEvents" ).AsArray() )
		{
			if( !item.IsObject() || !item.HasKey( "sequence" ) || !item.HasKey( "event" ) )
				continue;

			ShotSkipEvent skip;
			skip.iEvent = item.GetInt( "event", -1 );

			//"sequence": an index, or a name (a label, '*' = any text).
			skip.sequence = ParseSequenceSpec( item.Get( "sequence" ) );

			m_ShotSkipEvents.push_back( std::move( skip ) );
		}
	}

	//"shotSequences": [ "shoot*" ]: sequences (labels, '*' = any text) whose start stands for a shot, for models without
	//muzzle events.
	if( root.HasKey( "shotSequences" ) && root.Get( "shotSequences" ).IsArray() )
	{
		//An entry is a label pattern, or { "sequence": pattern, "forceDrawMuzzleFlash": true } (default false): the sequence
		//has no muzzle event of its own, but the game's fire event does flash, so draw the model's first muzzle event's flash.
		for( const auto& item : root.Get( "shotSequences" ).AsArray() )
		{
			if( item.IsObject() )
			{
				m_ShotSequences.push_back( item.HasKey( "sequence" ) ? ParseSequenceSpec( item.Get( "sequence" ) ) : SequenceSpec() );
				m_ShotForceFlash.push_back( item.HasKey( "forceDrawMuzzleFlash" ) && item.Get( "forceDrawMuzzleFlash" ).AsBool() );
			}
			else
			{
				m_ShotSequences.push_back( ParseSequenceSpec( item ) );
				m_ShotForceFlash.push_back( false );
			}
		}
	}

	//"emptySequences": [ "shoot_empty" ]: the "shoot empty" sequences (fire with an empty clip); the viewer plays the
	//generic dry-fire sound when one starts.
	if( root.HasKey( "emptySequences" ) && root.Get( "emptySequences" ).IsArray() )
	{
		for( const auto& item : root.Get( "emptySequences" ).AsArray() )
			m_EmptySequences.push_back( ParseSequenceSpec( item ) );
	}

	//"variables": { "bparam1": { "note": "...", "default": 1, "values": [ { "value": 1, "label": "silenced" }, 0 ],
	//"random": [ 0, 1 ], "bySequence": [ { "label": "*unsil*", "value": 0 } ] } }: the inputs of the fire handlers.
	if( root.HasKey( "variables" ) && root.Get( "variables" ).IsObject() )
	{
		for( const auto& [ name, item ] : root.Get( "variables" ).AsObject() )
		{
			if( !item.IsObject() )
				continue;

			ClientVariable variable;
			variable.name = name;
			variable.note = item.GetString( "note" );

			if( item.HasKey( "default" ) )
				variable.defaultValue = ReadClientValue( item.Get( "default" ) );

			if( item.HasKey( "values" ) && item.Get( "values" ).IsArray() )
			{
				for( const auto& choice : item.Get( "values" ).AsArray() )
				{
					if( choice.IsObject() )
						variable.values.push_back( { ReadClientValue( choice.Get( "value" ) ), choice.GetString( "label" ) } );
					else
						variable.values.push_back( { ReadClientValue( choice ), {} } );
				}
			}

			if( item.HasKey( "random" ) && item.Get( "random" ).IsArray() && item.Get( "random" ).AsArray().size() >= 2 )
			{
				variable.bRandom = true;
				variable.iRandomMin = item.Get( "random" ).AsArray()[ 0 ].AsInt();
				variable.iRandomMax = item.Get( "random" ).AsArray()[ 1 ].AsInt();
			}

			if( item.HasKey( "bySequence" ) && item.Get( "bySequence" ).IsArray() )
			{
				for( const auto& rule : item.Get( "bySequence" ).AsArray() )
				{
					if( rule.IsObject() && rule.HasKey( "label" ) && rule.HasKey( "value" ) )
						variable.bySequence.push_back( { ParseSequenceSpec( rule.Get( "label" ) ), ReadClientValue( rule.Get( "value" ) ) } );
				}
			}

			m_ClientVariables.push_back( std::move( variable ) );
		}
	}

	//"weaponIds": [ 5, 606 ]: the weapons using this model, the built-in "weaponId" choice. The weapons/*.json records
	//drawing this model add theirs after the json's (declared here: "when" tests below look the variable up).
	{
		std::vector<int> weaponIds;

		if( root.HasKey( "weaponIds" ) && root.Get( "weaponIds" ).IsArray() )
		{
			for( const auto& item : root.Get( "weaponIds" ).AsArray() )
				weaponIds.push_back( item.AsInt() );
		}

		for( const int iId : GetWeaponDataIds() )
		{
			if( std::find( weaponIds.begin(), weaponIds.end(), iId ) == weaponIds.end() )
				weaponIds.push_back( iId );
		}

		AddWeaponIdVariable( weaponIds );
	}

	//"sounds": [ { "event": "usp", "sample": "weapons/usp1.wav", "volume": 1.0, "pitch": [ 94, 109 ],
	//"when": { "bparam2": { "!=": 0 } } } ]; played at the muzzle events.
	if( root.HasKey( "sounds" ) && root.Get( "sounds" ).IsArray() )
	{
		for( const auto& item : root.Get( "sounds" ).AsArray() )
		{
			if( !item.IsObject() )
				continue;

			ClientSound sound;
			sound.sample = item.GetString( "sample" );

			if( sound.sample.empty() )
				continue;

			sound.eventName = item.GetString( "event" );
			sound.iMuzzleEvent = item.GetInt( "muzzleEvent", 0 );
			sound.iChannel = item.GetInt( "channel", 0 );
			sound.flVolume = item.GetFloat( "volume", 1.0f );
			sound.pitchAdd = item.GetString( "pitchAdd" );

			if( item.HasKey( "pitch" ) && item.Get( "pitch" ).IsArray() && item.Get( "pitch" ).AsArray().size() >= 2 )
			{
				const auto& pitch = item.Get( "pitch" ).AsArray();
				sound.iPitchMin = pitch[ 0 ].AsInt( 100 );
				sound.iPitchMax = pitch[ 1 ].AsInt( sound.iPitchMin );
			}

			if( item.HasKey( "when" ) )
				ReadClientConditions( item.Get( "when" ), m_ClientVariables, jsonFile, "sound '" + sound.sample + "'", sound.conditions );

			m_ClientSounds.push_back( std::move( sound ) );
		}
	}

	//"shells": [ { "event": "usp", "model": "models/pshell.mdl", "attachment": 1, "side": [ 1, -1 ], "spin": 5,
	//"bounce": 1, "velocityScale": 1.25, "upAdd": -50, "when": { ... }, "muzzleEvent": 5021 } ]; at the muzzle events.
	if( root.HasKey( "shells" ) && root.Get( "shells" ).IsArray() )
	{
		for( const auto& item : root.Get( "shells" ).AsArray() )
		{
			if( !item.IsObject() )
				continue;

			ClientShell shell;
			shell.model = item.GetString( "model" );

			if( shell.model.empty() )
				continue;

			shell.eventName = item.GetString( "event" );
			shell.iMuzzleEvent = item.GetInt( "muzzleEvent", 0 );
			shell.iAttachment = item.GetInt( "attachment", 1 );
			shell.iBounce = item.GetInt( "bounce", 1 );
			shell.iSpin = item.GetInt( "spin", 1 );
			shell.flVelocityScale = item.GetFloat( "velocityScale", 1.0f );
			shell.flUpAdd = item.GetFloat( "upAdd", 0.0f );

			//"sequence": one number, or [ min, max ] for RandomLong( min, max ) (the tempent's sequence, frame 0).
			if( item.HasKey( "sequence" ) )
			{
				const auto& sequence = item.Get( "sequence" );

				if( sequence.IsString() )
					shell.sequenceNames.push_back( sequence.AsString() );
				else if( sequence.IsArray() && !sequence.AsArray().empty() && sequence.AsArray()[ 0 ].IsString() )
				{
					for( const auto& name : sequence.AsArray() )
						shell.sequenceNames.push_back( name.AsString() );
				}
				else if( sequence.IsArray() && sequence.AsArray().size() >= 2 )
				{
					shell.iSequenceMin = sequence.AsArray()[ 0 ].AsInt();
					shell.iSequenceMax = sequence.AsArray()[ 1 ].AsInt();
				}
				else if( sequence.IsNumber() )
					shell.iSequenceMin = shell.iSequenceMax = sequence.AsInt();

				if( shell.iSequenceMax < shell.iSequenceMin )
					std::swap( shell.iSequenceMin, shell.iSequenceMax );
			}

			//"side": one sign for both hands, or [ cl_righthand 0, other values ].
			if( item.HasKey( "side" ) )
			{
				const auto& side = item.Get( "side" );

				if( side.IsArray() && side.AsArray().size() >= 2 )
				{
					shell.flSide[ 0 ] = side.AsArray()[ 0 ].AsFloat( 1.0f );
					shell.flSide[ 1 ] = side.AsArray()[ 1 ].AsFloat( -1.0f );
				}
				else if( side.IsNumber() )
					shell.flSide[ 0 ] = shell.flSide[ 1 ] = side.AsFloat( 1.0f );
			}

			//"roll": quarter turn of the right / up axes (1, -1, 0 none), one value for both hands or [ cl_righthand 0, other values ].
			if( item.HasKey( "roll" ) )
			{
				const auto& roll = item.Get( "roll" );
				const auto sign = []( const int iValue ) { return iValue > 0 ? 1 : ( iValue < 0 ? -1 : 0 ); };

				if( roll.IsArray() && roll.AsArray().size() >= 2 )
				{
					shell.iRoll[ 0 ] = sign( roll.AsArray()[ 0 ].AsInt() );
					shell.iRoll[ 1 ] = sign( roll.AsArray()[ 1 ].AsInt() );
				}
				else if( roll.IsNumber() )
					shell.iRoll[ 0 ] = shell.iRoll[ 1 ] = sign( roll.AsInt( 0 ) );
			}

			if( item.HasKey( "when" ) )
				ReadClientConditions( item.Get( "when" ), m_ClientVariables, jsonFile, "shell '" + shell.model + "'", shell.conditions );

			m_ClientShells.push_back( std::move( shell ) );
		}
	}

	//"smoke": [ { "event": "m82", "attachment": 0, "obey_cvar": true, "when": { ... }, "muzzleEvent": 5001,
	//"puffs": [ { "type": 3, "speed": 3, "scale": 0.25, "color": [ 25, 25, 25 ], "framerate": 35, "wind": false } ] } ];
	//at the muzzle events, like the shells.
	if( root.HasKey( "smoke" ) && root.Get( "smoke" ).IsArray() )
	{
		for( const auto& item : root.Get( "smoke" ).AsArray() )
		{
			if( !item.IsObject() || !item.HasKey( "puffs" ) || !item.Get( "puffs" ).IsArray() )
				continue;

			ClientSmoke smoke;
			smoke.eventName = item.GetString( "event" );
			smoke.iMuzzleEvent = item.GetInt( "muzzleEvent", 0 );
			smoke.iAttachment = item.GetInt( "attachment", 0 );
			smoke.bObeyCvar = !item.HasKey( "obey_cvar" ) || item.Get( "obey_cvar" ).AsBool( true );
			smoke.flForward = item.GetFloat( "forward", 0.0f );

			//"randomScale": [ min, max ], drawn once per shot and added to every puff's "scale".
			if( item.HasKey( "randomScale" ) && item.Get( "randomScale" ).IsArray() && item.Get( "randomScale" ).AsArray().size() >= 2 )
			{
				smoke.bRandomScale = true;
				smoke.flRandomScale[ 0 ] = item.Get( "randomScale" ).AsArray()[ 0 ].AsFloat( 0.0f );
				smoke.flRandomScale[ 1 ] = item.Get( "randomScale" ).AsArray()[ 1 ].AsFloat( 0.0f );
			}

			for( const auto& entry : item.Get( "puffs" ).AsArray() )
			{
				if( !entry.IsObject() )
					continue;

				ClientSmokePuff puff;
				puff.iType = entry.GetInt( "type", 3 );
				puff.iSpeed = entry.GetInt( "speed", 0 );
				puff.flScale = entry.GetFloat( "scale", 0.0f );
				puff.flFrameRate = entry.GetFloat( "framerate", 10.0f );
				puff.bWind = entry.HasKey( "wind" ) && entry.Get( "wind" ).AsBool( false );
				puff.flForwardVelocity = entry.GetFloat( "forwardVelocity", 0.0f );

				if( entry.HasKey( "color" ) && entry.Get( "color" ).IsArray() && entry.Get( "color" ).AsArray().size() >= 3 )
				{
					const auto& color = entry.Get( "color" ).AsArray();

					for( int i = 0; i < 3; ++i )
						puff.vecColor[ i ] = color[ i ].AsFloat( 255.0f );
				}

				smoke.puffs.push_back( puff );
			}

			if( item.HasKey( "when" ) )
				ReadClientConditions( item.Get( "when" ), m_ClientVariables, jsonFile, "smoke '" + smoke.eventName + "'", smoke.conditions );

			if( !smoke.puffs.empty() )
				m_ClientSmokes.push_back( std::move( smoke ) );
		}
	}

	//"sequenceEffects": [ { "sequences": [ "red_*" ], "steps": [ { "attach": "sprites/x.spr", "attachment": 0,
	//"scale": 0.03, "fps": 10, "flags": 9 }, { "remove": "nonPersistent" }, { "loopSound": "weapons/x.wav",
	//"interval": 2.97 }, { "stopSound": true } ] } ]: run when the view model's sequence changes to a matching one.
	ReadSequenceEffects( root, jsonFile, DataType::Client, m_ClientVariables, m_SequenceEffects );

	if( root.HasKey( "muzzleOptionAdd" ) )
	{
		const auto& value = root.Get( "muzzleOptionAdd" );

		if( value.IsNumber() )
			m_MuzzleOptionAdds.push_back( { {}, value.AsInt() } );
		else if( value.IsArray() )
		{
			for( const auto& item : value.AsArray() )
			{
				if( !item.IsObject() )
					continue;

				ClientMuzzleOptionAdd add;
				add.iAdd = item.GetInt( "add", 0 );

				if( item.HasKey( "when" ) )
					ReadClientConditions( item.Get( "when" ), m_ClientVariables, jsonFile, "muzzleOptionAdd", add.conditions );

				m_MuzzleOptionAdds.push_back( std::move( add ) );
			}
		}
	}

	if( !root.HasKey( "viewModelParts" ) || !root.Get( "viewModelParts" ).IsArray() )
		return;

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

		part.flStartTime = m_flViewEffectClock;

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
	part.flStartTime = m_flViewEffectClock;

	LoadViewModelPartPaintConfig( part );
	RebuildViewModelPartOverrides( part );

	m_ViewModelParts.emplace_back( std::move( part ) );

	return true;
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
		m_ViewModelParts[ uiIndex ].flStartTime = m_flViewEffectClock;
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

		//The attached view models play on the weapon's clock: it stops with the sequence (or at speed 0).
		m_flViewEffectClock += dt * m_flFrameRate;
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
			event.iFrame = pevent[ index ].frame;
			event.pszOptions = pevent[ index ].options;
			event.iSequence = m_iSequence;
			event.iIndex = index;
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

const char* CStudioModelEntity::GetDataTypeName( DataType type )
{
	switch( type )
	{
	case DataType::Hw:	return "hw";
	case DataType::Mp:	return "mp";
	default:			return "client";
	}
}

bool CStudioModelEntity::CheckDataType( const util::JsonValue& root, DataType expected, const std::string& jsonFile )
{
	if( !root.HasKey( "type" ) )
		return true;

	const std::string type = root.GetString( "type" );

	if( type == GetDataTypeName( expected ) )
		return true;

	Warning( "'%s': type \"%s\", expected \"%s\"; not used\n", jsonFile.c_str(), type.c_str(), GetDataTypeName( expected ) );
	return false;
}

void CStudioModelEntity::LoadServerConfig()
{
	//The client data cleared m_SequenceEffects; only this file's state is reset here.
	m_ServerConfigFile.clear();
	m_ServerConfigSource.clear();

	if( !m_pModel )
		return;

	const std::string& modelFileName = m_pModel->GetFileName();
	const auto modelPath = std::filesystem::u8path( modelFileName );
	const auto fileName = std::filesystem::u8path( modelPath.stem().u8string() + ".server.json" );

	std::error_code error;
	std::filesystem::path jsonPath;

	//Same lookup as the client data: next to the model (not for a model opened from the archives), then data/csomv/servers/.
	if( !filesystem::IsOpenedFromArchives( modelFileName ) )
	{
		if( auto local = modelPath.parent_path() / fileName; std::filesystem::is_regular_file( local, error ) )
			jsonPath = std::move( local );
	}

	if( jsonPath.empty() )
	{
		if( auto shared = filesystem::GetCsomvDataDir() / "servers" / fileName; std::filesystem::is_regular_file( shared, error ) )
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

	if( !CheckDataType( root, DataType::Mp, jsonFile ) )
		return;

	m_ServerConfigFile = jsonFile;
	m_ServerConfigSource = root.GetString( "source" );

	//Merged into the client's list: one lookup per sequence change for both.
	const size_t uiBefore = m_SequenceEffects.size();

	ReadSequenceEffects( root, jsonFile, DataType::Mp, m_ClientVariables, m_SequenceEffects );

	Message( "Loaded server data from '%s' (%u sequence effects)\n", jsonFile.c_str(),
		static_cast<unsigned int>( m_SequenceEffects.size() - uiBefore ) );
}

void CStudioModelEntity::SetModel( studiomdl::CStudioModel* pModel )
{
	//TODO: release old model.
	m_pModel = pModel;

	m_EnvMapPreviews.clear();

	LoadClientConfig();
	LoadServerConfig();
	LoadEngineConfig();
	AddEngineSkinWeaponIds();

	LoadWeaponPaintConfig();
	RebuildTextureOverrides();

	//TODO: reinit entity settings
}

int CStudioModelEntity::GetNumFrames() const
{
	const mstudioseqdesc_t* const pseqdesc = m_pModel->GetStudioHeader()->GetSequence( m_iSequence );

	return pseqdesc->numframes;
}

void CStudioModelEntity::RestartSequence()
{
	if( !m_pModel )
		return;

	SetFrame( 0 );
	m_flLastEventCheck = 0;

	for( size_t i = 0; i < m_ViewModelParts.size(); ++i )
		RestartViewModelPart( i );

	//The sequence's effects run again, as for a new sequence.
	m_iEffectSequence = -1;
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
