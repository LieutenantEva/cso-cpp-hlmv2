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
//The built-in variable: the weapon picked in the Weapon State tab.
const char* const GAME_ID = "gameId";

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

//"when": { "<variable>": <value> } or { "<variable>": { "<op>": <value>, "mod": n } }; all must hold. A test looks a variable up in
//the model that has the test ("" = the main model), then in the main model.
struct ReadContext
{
	const std::vector<CStudioModelEntity::ClientVariable>& variables;
	std::string model;
	std::string jsonFile;
};

void ReadConditions( const util::JsonValue& item, const ReadContext& context, std::vector<CStudioModelEntity::ClientCondition>& conditions )
{
	const auto& when = item.Get( "when" );

	if( !when.IsObject() )
		return;

	for( const auto& [ name, test ] : when.AsObject() )
	{
		if( name != GAME_ID && std::none_of( context.variables.begin(), context.variables.end(), [ &, &name = name ]( const auto& variable )
			{ return variable.name == name && ( variable.model.empty() || variable.model == context.model ); } ) )
			Warning( "'%s': \"when\" tests undeclared variable '%s' (never matches)\n", context.jsonFile.c_str(), name.c_str() );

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
				Warning( "'%s': unknown operator '%s' for '%s'\n", context.jsonFile.c_str(), op.c_str(), name.c_str() );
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

//A key that is one value or a list of them.
std::vector<util::JsonValue> ReadList( const util::JsonValue& item, const std::string& key )
{
	const auto& value = item.Get( key );

	if( value.IsArray() )
		return value.AsArray();

	return value.IsNull() ? std::vector<util::JsonValue>() : std::vector<util::JsonValue>{ value };
}

std::vector<std::string> ReadPaths( const util::JsonValue& item )
{
	std::vector<std::string> paths;

	for( const auto& path : ReadList( item, "path" ) )
	{
		if( !path.AsString().empty() )
			paths.push_back( modeldata::ToGamePath( path.AsString() ) );
	}

	return paths;
}

std::vector<int> ReadIntegers( const util::JsonValue& item, const std::string& key )
{
	std::vector<int> values;

	for( const auto& value : ReadList( item, key ) )
		values.push_back( value.AsInt() );

	return values;
}

std::vector<CStudioModelEntity::SequenceSpec> ReadSequences( const util::JsonValue& item )
{
	std::vector<CStudioModelEntity::SequenceSpec> sequences;

	for( const auto& sequence : ReadList( item, "sequence" ) )
		sequences.push_back( CStudioModelEntity::ParseSequenceSpec( sequence ) );

	return sequences;
}

//A number or [ min, max ].
template<typename T>
void ReadRange( const util::JsonValue& value, T& low, T& high )
{
	if( value.IsNumber() )
		low = high = static_cast<T>( value.AsDouble() );
	else if( value.IsArray() && value.AsArray().size() >= 2 )
	{
		low = static_cast<T>( value.AsArray()[ 0 ].AsDouble() );
		high = static_cast<T>( value.AsArray()[ 1 ].AsDouble() );

		if( high < low )
			std::swap( low, high );
	}
}

void ReadVariables( const util::JsonValue& entry, const std::string& model, const std::string& jsonFile, std::vector<CStudioModelEntity::ClientVariable>& variables )
{
	using ClientVariable = CStudioModelEntity::ClientVariable;

	if( !entry.Get( "variables" ).IsObject() )
		return;

	for( const auto& [ name, item ] : entry.Get( "variables" ).AsObject() )
	{
		if( !item.Get( "values" ).IsArray() || item.Get( "values" ).AsArray().empty() )
		{
			Warning( "'%s': variable '%s' has no \"values\"; not used\n", jsonFile.c_str(), name.c_str() );
			continue;
		}

		//The client's and the server's data can both have it: their lists are combined.
		auto it = std::find_if( variables.begin(), variables.end(), [ &, &name = name ]( const ClientVariable& variable ) { return variable.name == name && variable.model == model; } );

		if( it == variables.end() )
		{
			it = variables.emplace( variables.end() );
			it->name = name;
			it->model = model;
		}

		if( it->note.empty() )
			it->note = item.GetString( "note" );

		//The first file's default stays.
		bool bDefault = !it->values.empty();

		for( const auto& valueItem : item.Get( "values" ).AsArray() )
		{
			ClientVariable::Choice choice;
			choice.name = valueItem.GetString( "name" );

			if( const auto& value = valueItem.Get( "value" ); value.IsArray() )
			{
				choice.bRandom = true;
				ReadRange( value, choice.iRandomMin, choice.iRandomMax );
			}
			else
				choice.value = ReadClientValue( value );

			if( valueItem.GetBool( "isDefault", false ) && !bDefault )
			{
				it->uiDefault = it->values.size();
				bDefault = true;
			}

			it->values.push_back( std::move( choice ) );
		}

		if( item.Get( "setBySequences" ).IsArray() )
		{
			for( const auto& rule : item.Get( "setBySequences" ).AsArray() )
				it->bySequence.push_back( { ReadSequences( rule ), ReadClientValue( rule.Get( "value" ) ) } );
		}
	}
}

bool ReadEffectStep( const util::JsonValue& item, const ReadContext& context, CStudioModelEntity::ClientEffectStep& step )
{
	using Step = CStudioModelEntity::ClientEffectStep;

	const char* const pszFile = context.jsonFile.c_str();
	const std::string type = item.GetString( "type" );
	const auto paths = ReadPaths( item );

	step.flDelay = item.GetFloat( "delay", 0.0f );
	ReadConditions( item, context, step.conditions );

	if( type == "sound" )
	{
		const int iMode = item.GetInt( "mode", 0 );

		step.type = iMode == 1 ? Step::Type::LoopSound : ( iMode == 2 ? Step::Type::StopSound : Step::Type::Sound );
		step.samples = paths;
		step.iChannel = item.GetInt( "channel", 0 );
		step.flVolume = item.GetFloat( "volume", 1.0f );
		ReadRange( item.Get( "pitch" ), step.iPitchMin, step.iPitchMax );
		step.flInterval = item.GetFloat( "loopInterval", 0.0f );
		step.bNoCutting = item.GetBool( "loopNoCutting", false );

		if( iMode < 0 || iMode > 2 || ( iMode != 2 && paths.empty() ) || ( iMode == 1 && paths.size() != 1 ) )
		{
			Warning( "'%s': sound step with mode %d and %u paths; not used\n", pszFile, iMode, static_cast<unsigned int>( paths.size() ) );
			return false;
		}

		return true;
	}

	if( type == "spawner" )
	{
		step.type = Step::Type::Spawner;
		step.spawnSprites = paths;
		step.flInterval = item.GetFloat( "interval", 1.0f );
		step.flFrameRate = item.GetFloat( "fps", 10.0f );
		step.flLife = item.GetFloat( "life", 1.0f );
		ReadRange( item.Get( "randomGrowthRate" ), step.flGrowMin, step.flGrowMax );

		for( const auto& setItem : ReadList( item, "roundRobins" ) )
		{
			std::vector<Step::SpawnSprite> set;

			if( setItem.IsArray() )
			{
				for( const auto& spriteItem : setItem.AsArray() )
				{
					Step::SpawnSprite sprite;
					sprite.attachments = ReadIntegers( spriteItem, "startAttachment" );
					sprite.endAttachments = ReadIntegers( spriteItem, "endAttachment" );
					sprite.flScale = spriteItem.GetFloat( "startScale", 1.0f );

					if( !sprite.attachments.empty() )
						set.push_back( std::move( sprite ) );
				}
			}

			step.spawnSets.push_back( std::move( set ) );
		}

		if( step.spawnSets.empty() || step.spawnSprites.empty() )
		{
			Warning( "'%s': spawner step without \"path\" or \"roundRobins\"; not used\n", pszFile );
			return false;
		}

		return true;
	}

	const std::string attachType = item.GetString( "attachType" );

	if( type != "attach" )
	{
		Warning( "'%s': unknown effect step type \"%s\"\n", pszFile, type.c_str() );
		return false;
	}

	if( attachType == "sprite_remove" )
	{
		step.type = Step::Type::RemoveSprites;
		step.bRemoveAll = item.GetInt( "removeType", 0 ) == 0;
		return true;
	}

	if( paths.empty() )
	{
		Warning( "'%s': attach step \"%s\" without a \"path\"; not used\n", pszFile, attachType.c_str() );
		return false;
	}

	step.path = paths.front();
	step.flLife = item.GetFloat( "life", -1.0f );
	step.bSkipIfLast = item.GetBool( "skipIfLast", false );

	if( attachType == "sprite" )
	{
		step.type = Step::Type::AttachSprite;
		step.leftHandPath = modeldata::ToGamePath( item.GetString( "leftHandPath" ) );
		step.iAttachment = item.GetInt( "attachment", 0 );
		step.flScale = item.GetFloat( "sizeScale", 1.0f );
		step.flFrameRate = item.GetFloat( "fps", 10.0f );
		step.iFlags = item.GetInt( "flags", 0 );
		return true;
	}

	if( attachType == "model" )
	{
		step.type = Step::Type::AttachModel;
		step.flFrameRate = item.GetFloat( "frameRate", 1.0f );

		//One label, one index, or [ min, max ].
		if( const auto& sequence = item.Get( "sequence" ); sequence.IsArray() )
			ReadRange( sequence, step.iSequenceMin, step.iSequenceMax );
		else if( sequence.IsNull() )
			step.modelSequence.iIndex = 0;
		else
			step.modelSequence = CStudioModelEntity::ParseSequenceSpec( sequence );

		return true;
	}

	if( attachType == "model_standalone" )
	{
		step.type = Step::Type::AttachStandalone;

		for( const auto& stateItem : ReadList( item, "states" ) )
		{
			Step::ModelState state;
			state.name = stateItem.GetString( "name" );
			ReadConditions( stateItem, context, state.conditions );

			const auto& sequence = stateItem.Get( "sequence" );
			state.bFollowSequence = sequence.IsNumber() && sequence.AsInt() < 0;

			if( sequence.IsNull() )
				state.sequence.iIndex = 0;
			else
				state.sequence = CStudioModelEntity::ParseSequenceSpec( sequence );

			state.iSkin = stateItem.GetInt( "skin", 0 );
			state.iBody = stateItem.GetInt( "body", 0 );
			state.flStartFrame = stateItem.GetFloat( "startFrame", 0.0f );
			state.flFrameRate = stateItem.GetFloat( "frameRate", 1.0f );
			step.states.push_back( std::move( state ) );
		}

		return true;
	}

	Warning( "'%s': unknown attachType \"%s\"\n", pszFile, attachType.c_str() );
	return false;
}

//The "effects" of a model's client or server data, appended to effects.
void ReadEffects( const util::JsonValue& entry, const ReadContext& context, std::vector<CStudioModelEntity::ClientSequenceEffect>& effects )
{
	for( const auto& item : ReadList( entry, "effects" ) )
	{
		CStudioModelEntity::ClientSequenceEffect effect;
		effect.sequences = ReadSequences( item );
		effect.bEachLoop = item.GetBool( "eachSequenceLoop", false );
		ReadConditions( item, context, effect.conditions );

		for( const auto& stepItem : ReadList( item, "steps" ) )
		{
			CStudioModelEntity::ClientEffectStep step;

			if( ReadEffectStep( stepItem, context, step ) )
				effect.steps.push_back( std::move( step ) );
		}

		effects.push_back( std::move( effect ) );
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

std::string CStudioModelEntity::ClientVariable::Choice::ToString() const
{
	return bRandom ? "random " + std::to_string( iRandomMin ) + " - " + std::to_string( iRandomMax ) : value.ToString();
}

bool CStudioModelEntity::MatchesAny( const std::vector<SequenceSpec>& specs, const int iSequence, const char* const pszLabel )
{
	return std::any_of( specs.begin(), specs.end(), [ = ]( const SequenceSpec& spec ) { return SequenceMatches( spec, iSequence, pszLabel ); } );
}

const char* CStudioModelEntity::GetSequenceLabel( const int iSequence ) const
{
	if( !m_pModel || iSequence < 0 || iSequence >= m_pModel->GetStudioHeader()->numseq )
		return "";

	return m_pModel->GetStudioHeader()->GetSequence( iSequence )->label;
}

void CStudioModelEntity::SetClientVariablePick( const size_t uiVariable, const int iPicked )
{
	if( uiVariable >= m_ClientVariables.size() )
		return;

	auto& variable = m_ClientVariables[ uiVariable ];
	variable.iPicked = iPicked >= 0 && iPicked < static_cast<int>( variable.values.size() ) ? iPicked : -1;

	//The paint list depends on the weapon.
	if( variable.name == GAME_ID && variable.model.empty() )
		RefillWeaponPaints();
}

std::map<std::string, CStudioModelEntity::ClientValue> CStudioModelEntity::EvaluateClientVariables( const std::string& model, const int iModelSequence, const char* const pszModelLabel ) const
{
	std::map<std::string, ClientValue> values;

	const auto evaluate = [ &values ]( const ClientVariable& variable, const int iSequence, const char* const pszLabel )
	{
		if( variable.iPicked < 0 )
		{
			const auto rule = std::find_if( variable.bySequence.begin(), variable.bySequence.end(),
				[ & ]( const ClientVariable::SequenceRule& rule ) { return MatchesAny( rule.sequences, iSequence, pszLabel ); } );

			if( rule != variable.bySequence.end() )
			{
				values[ variable.name ] = rule->value;
				return;
			}
		}

		const auto& choice = variable.values[ variable.iPicked >= 0 ? static_cast<size_t>( variable.iPicked ) : variable.uiDefault ];

		ClientValue value = choice.value;

		if( choice.bRandom )
			value.flNumber = choice.iRandomMin + std::rand() % ( std::max( 0, choice.iRandomMax - choice.iRandomMin ) + 1 );

		values[ variable.name ] = std::move( value );
	};

	for( const auto& variable : m_ClientVariables )
	{
		if( variable.model.empty() )
			evaluate( variable, m_iSequence, GetSequenceLabel( m_iSequence ) );
	}

	if( !model.empty() )
	{
		for( const auto& variable : m_ClientVariables )
		{
			if( variable.model == model )
				evaluate( variable, iModelSequence, pszModelLabel );
		}
	}

	return values;
}

bool CStudioModelEntity::SteadyConditionsHold( const std::vector<ClientCondition>& conditions, const std::map<std::string, ClientValue>& values ) const
{
	std::vector<ClientCondition> steady;

	for( const auto& condition : conditions )
	{
		const auto it = std::find_if( m_ClientVariables.begin(), m_ClientVariables.end(),
			[ & ]( const ClientVariable& variable ) { return variable.model.empty() && variable.name == condition.variable; } );

		if( it == m_ClientVariables.end() || !it->values[ it->iPicked >= 0 ? static_cast<size_t>( it->iPicked ) : it->uiDefault ].bRandom )
			steady.push_back( condition );
	}

	return ClientConditionsHold( steady, values );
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

	//The variables' values now, for the bodypart effects.
	std::map<std::string, ClientValue> bodyPartValues;

	if( !m_ClientBodyPartScrolls.empty() || !m_ClientBodyPartTints.empty() )
		bodyPartValues = EvaluateClientVariables();

	//The client's per-bodypart UV scroll; parts below copy it, as they are drawn with the view entity.
	if( HasBodyPartUVScroll() || !m_ClientBodyPartScrolls.empty() )
	{
		m_BodyPartUVScrollNow = m_BodyPartUVScroll;

		for( const auto& scroll : m_ClientBodyPartScrolls )
		{
			if( ClientConditionsHold( scroll.conditions, bodyPartValues ) )
				m_BodyPartUVScrollNow[ scroll.iBodyPart ] = scroll.speed;
		}

		renderInfo.pBodyPartUVScroll = m_BodyPartUVScrollNow.data();
	}

	//The client's per-bodypart colour; the entries whose "when" holds now, the last one of a bodypart wins.
	if( !m_ClientBodyPartTints.empty() )
	{
		const float flNow = static_cast<float>( WorldTime.GetCurrentTime() );
		const float flFrameTime = m_flBodyPartTintTime < 0 ? 0.0f : std::max( 0.0f, flNow - m_flBodyPartTintTime );
		m_flBodyPartTintTime = flNow;

		std::array<const ClientBodyPartTint*, studiomdl::MAX_UVSCROLL_BODYPARTS> active{};

		for( const auto& tint : m_ClientBodyPartTints )
		{
			if( ClientConditionsHold( tint.conditions, bodyPartValues ) )
				active[ tint.iBodyPart ] = &tint;
		}

		for( size_t uiPart = 0; uiPart < active.size(); ++uiPart )
		{
			float& flAmount = m_flBodyPartTintAmount[ uiPart ];

			if( const auto pTint = active[ uiPart ] )
			{
				m_BodyPartTintColor[ uiPart ] = pTint->color;

				//"speed" is in strength per second: 0 leaves it, less than 0 sets it at once.
				const float flStep = pTint->flSpeed * flFrameTime;

				if( pTint->flSpeed < 0 )
					flAmount = pTint->flTarget;
				else if( flAmount < pTint->flTarget )
					flAmount = std::min( pTint->flTarget, flAmount + flStep );
				else
					flAmount = std::max( pTint->flTarget, flAmount - flStep );
			}

			const auto& color = m_BodyPartTintColor[ uiPart ];
			m_BodyPartTintNow[ uiPart ].r = 1.0f + ( color.r - 1.0f ) * flAmount;
			m_BodyPartTintNow[ uiPart ].g = 1.0f + ( color.g - 1.0f ) * flAmount;
			m_BodyPartTintNow[ uiPart ].b = 1.0f + ( color.b - 1.0f ) * flAmount;
		}

		renderInfo.pBodyPartTint = m_BodyPartTintNow.data();
	}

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
	for( auto& part : m_ViewModelParts )
	{
		if( !part.bEnabled )
			continue;

		studiomdl::CModelRenderInfo partInfo = renderInfo;

		partInfo.bMergeBones = true;

		//The flash and the tempents of the main model belong to its attachments; the part has its own (its events and json).
		partInfo.pMuzzleFlash = nullptr;
		partInfo.pSpriteTempEnts = nullptr;
		partInfo.iNumSpriteTempEnts = 0;

		{
			const float flNow = static_cast<float>( WorldTime.GetCurrentTime() );
			const float flFrameTime = part.flTempEntTime < 0 ? 0.0f : std::max( 0.0f, flNow - part.flTempEntTime );

			part.flTempEntTime = flNow;
			UpdateSpriteTempEntList( part.tempEnts, flFrameTime, flNow );

			if( !part.tempEnts.empty() && !( flags & renderer::DrawFlag::NODRAW ) )
			{
				partInfo.pSpriteTempEnts = part.tempEnts.data();
				partInfo.iNumSpriteTempEnts = static_cast<int>( part.tempEnts.size() );
			}

			ShellTempEnt& flash = part.flash;

			if( flash.bMuzzleFlash && flash.bFlashAnimate )
			{
				const float flElapsed = flNow - flash.flFlashStart;
				const int iFrames = flash.muzzleFlash.pSprite ? flash.muzzleFlash.pSprite->numframes : 0;
				const int iFrame = static_cast<int>( flElapsed * flash.flFlashRate );

				if( iFrames <= 0 || flElapsed >= flash.flFlashLife || ( !flash.bFlashLoop && iFrame >= iFrames ) )
					flash.bMuzzleFlash = false;
				else if( !( flags & renderer::DrawFlag::NODRAW ) )
				{
					flash.muzzleFlash.iFrame = iFrame % iFrames;
					partInfo.pMuzzleFlash = &flash.muzzleFlash;
				}
			}
			else if( flash.bMuzzleFlash )
			{
				if( flash.bMuzzleFlashDrawn && flNow >= flash.flMuzzleFlashEnd )
					flash.bMuzzleFlash = false;
				else if( !( flags & renderer::DrawFlag::NODRAW ) )
					partInfo.pMuzzleFlash = &flash.muzzleFlash;
			}
		}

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
		partInfo.iBodygroup = part.current.iBodygroup < 0 ? GetBodygroup() : part.current.iBodygroup;
		partInfo.iSkin = part.current.iSkin < 0 ? GetSkin() : part.current.iSkin;

		g_pStudioMdlRenderer->DrawModel( &partInfo, flags );

		if( partInfo.pMuzzleFlash )
			part.flash.bMuzzleFlashDrawn = true;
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
	else
	{
		ApplySpriteEngineData( name, pSprite );
	}

	m_MuzzleSprites[ iIndex ] = pSprite;

	return pSprite;
}

void CStudioModelEntity::UpdateSpriteTempEnts( const float flTime )
{
	const float flFrameTime = m_flSpriteTempEntTime < 0 ? 0.0f : std::max( 0.0f, flTime - m_flSpriteTempEntTime );

	m_flSpriteTempEntTime = flTime;

	UpdateSpriteTempEntList( m_SpriteTempEnts, flFrameTime, flTime );
}

void CStudioModelEntity::UpdateSpriteTempEntList( std::vector<studiomdl::SpriteTempEnt>& list, const float flFrameTime, const float flTime )
{
	for( auto& tempEnt : list )
	{
		//hw.dll sub_1809108E0 (the type 3 attach effect's think): the scale grows, the amount fades over the second half of the life.
		if( tempEnt.flGrow > 0.0f )
			tempEnt.flScale += flFrameTime * tempEnt.flGrow;

		if( tempEnt.iEndAttachment >= 0 && tempEnt.flAlphaLife > 0.0f )
			tempEnt.flPath = 1.0f - ( tempEnt.flDie - flTime ) / tempEnt.flAlphaLife;

		if( tempEnt.flAlphaLife > 0.0f )
		{
			const float flRemaining = tempEnt.flDie - flTime;

			tempEnt.flAmount = std::max( 0.0f, std::min( 100.0f, flRemaining * 100.0f / ( tempEnt.flAlphaLife * 0.5f ) ) ) / 255.0f;
		}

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
	list.erase( std::remove_if( list.begin(), list.end(),
		[ flTime ]( const studiomdl::SpriteTempEnt& tempEnt ) { return flTime > tempEnt.flDie; } ), list.end() );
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

//A sequence of an attached model, by index or label; clamped to the model's.
int FindSequence( const studiohdr_t* pHdr, const CStudioModelEntity::SequenceSpec& spec )
{
	if( spec.iIndex >= 0 )
		return std::clamp( spec.iIndex, 0, std::max( 0, pHdr->numseq - 1 ) );

	for( int i = 0; i < pHdr->numseq; ++i )
	{
		if( MatchLabelPattern( spec.pattern.c_str(), pHdr->GetSequence( i )->label ) )
			return i;
	}

	Warning( "Sequence '%s' not found in the attached model\n", spec.pattern.c_str() );
	return 0;
}

//sv_gravity: HUD_TempEntUpdate takes the gravity the engine passes (cl_gravity), 800 by default.
constexpr float CLIENT_GRAVITY = 800.0f;

//EV_EjectBrass passes 2.0 as the tempent's life (R_TempModel: die = cl.time + life).
constexpr float SHELL_LIFE = 2.0f;

//Attach effects without a life live 1e9 s (hw.dll sub_180910070).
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
	else
	{
		ApplySpriteEngineData( name, pSprite );
	}

	m_EffectSprites[ name ] = pSprite;

	return pSprite;
}

void CStudioModelEntity::EjectShell( const ClientShell& shell, const int iRightHand )
{
	if( !m_pModel )
		return;

	const float flTime = static_cast<float>( WorldTime.GetCurrentTime() );

	studiomdl::CStudioModel* const pModel = GetShellModel( shell.models[ ClientRandomLong( 0, static_cast<int>( shell.models.size() ) - 1 ) ] );

	if( !pModel )
		return;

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

	//R_TempModel: a sound type (every shell has one) adds FTENT_ROTATE with a random angular velocity, which EV_EjectBrass
	//multiplies by its spin argument; the body is random among the model's body combinations; angles start at the view's yaw
	//(0 here).
	tempEnt.bRotate = true;
	tempEnt.vecAVelocity = glm::vec3(
		ClientRandomFloat( -512.0f, 511.0f ),
		ClientRandomFloat( -256.0f, 255.0f ),
		ClientRandomFloat( -256.0f, 255.0f ) ) * shell.flSpinScale;

	const studiohdr_t* const pHdr = pModel->GetStudioHeader();

	int iVariations = 1;

	for( int i = 0; i < pHdr->numbodyparts; ++i )
		iVariations *= std::max( 1, pHdr->GetBodypart( i )->nummodels );

	tempEnt.iBody = ClientRandomLong( 0, iVariations - 1 );
	tempEnt.flDie = flTime + SHELL_LIFE;

	m_Shells.push_back( tempEnt );
}

void CStudioModelEntity::MakeSmoke( const ClientSmoke& smoke )
{
	//The handlers test byte_182D1E8F8 (the gunsmoke command) before calling sub_180ED95A0.
	if( !m_pModel || ( smoke.bObeyCvar && !gunsmoke.GetBool() ) )
		return;

	const float flTime = static_cast<float>( WorldTime.GetCurrentTime() );

	//"randomSizeScale": one RandomFloat per shot that the handler adds to its puffs' scales (usp, luger: 0.1 - 0.25).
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
		if( !shell.bPlaced || !shell.pModel || shell.bHidden )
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

		info.iBodygroup = shell.iBody < 0 ? GetBodygroup() : shell.iBody;
		info.iSkin = shell.iSkin < 0 ? GetSkin() : shell.iSkin;
		info.pLocalTransform = &local;

		//The flash of the model's own muzzle events (at its own attachment), drawn for at least one frame.
		if( shell.bMuzzleFlash && shell.bFlashAnimate )
		{
			//An effect event of the model (#I...): its sprite plays by itself, once or looping, for its life.
			const float flElapsed = static_cast<float>( WorldTime.GetCurrentTime() ) - shell.flFlashStart;
			const int iFrames = shell.muzzleFlash.pSprite ? shell.muzzleFlash.pSprite->numframes : 0;
			const int iFrame = static_cast<int>( flElapsed * shell.flFlashRate );

			if( iFrames <= 0 || flElapsed >= shell.flFlashLife || ( !shell.bFlashLoop && iFrame >= iFrames ) )
				shell.bMuzzleFlash = false;
			else if( !( flags & renderer::DrawFlag::NODRAW ) )
			{
				shell.muzzleFlash.iFrame = iFrame % iFrames;
				info.pMuzzleFlash = &shell.muzzleFlash;
			}
		}
		else if( shell.bMuzzleFlash )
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

void CStudioModelEntity::HandleMuzzleEvent( const CAnimEvent& event, const bool bFlash, const bool bViewModel, const int iRightHand )
{
	//The handler's inputs for this shot (event args, random rolls, mode) all come from the data's "variables"; everything the
	//shot does sees the same values.
	Shot shot;
	shot.iEvent = event.iEvent;
	shot.bViewModel = bViewModel;
	shot.iRightHand = iRightHand;
	shot.values = EvaluateClientVariables();

	if( bFlash )
	{
		shot.iFlashEvent = event.iEvent;
		shot.flashOptions = event.pszOptions ? event.pszOptions : "";
	}

	const char* const pszLabel = GetSequenceLabel( event.iSequence );

	for( const auto& fire : m_ClientWeaponFires )
	{
		if( !fire.bChangesEvent )
			continue;

		if( fire.iEventIndex >= 0 ? fire.iEventIndex != event.iIndex : ( fire.iMuzzleEvent >= 0 && fire.iMuzzleEvent != event.iEvent ) )
			continue;

		if( !MatchesAny( fire.sequences, event.iSequence, pszLabel ) || !ClientConditionsHold( fire.conditions, shot.values ) )
			continue;

		shot.mode = fire.mode;
		shot.iMuzzleOptionAdd = fire.iMuzzleOptionAdd;

		if( fire.flDelay > 0 )
		{
			shot.flDue = static_cast<float>( WorldTime.GetCurrentTime() ) + fire.flDelay;
			m_PendingShots.push_back( std::move( shot ) );
			return;
		}

		break;
	}

	FireShot( shot );
}

void CStudioModelEntity::UpdateShots( const bool bFlash, const bool bViewModel, const int iRightHand )
{
	const float flNow = static_cast<float>( WorldTime.GetCurrentTime() );

	for( size_t i = 0; i < m_PendingShots.size(); )
	{
		if( m_PendingShots[ i ].flDue > flNow )
		{
			++i;
			continue;
		}

		const Shot shot = std::move( m_PendingShots[ i ] );
		m_PendingShots.erase( m_PendingShots.begin() + i );
		FireShot( shot );
	}

	for( size_t i = 0; i < m_PendingShotEvents.size(); )
	{
		if( m_PendingShotEvents[ i ].flDue > flNow )
		{
			++i;
			continue;
		}

		const PendingShotEvent pending = std::move( m_PendingShotEvents[ i ] );
		m_PendingShotEvents.erase( m_PendingShotEvents.begin() + i );

		if( pending.pSound )
			PlayFireSound( *pending.pSound, pending.values );
		else if( pending.pShell )
			EjectShell( *pending.pShell, pending.iRightHand );
		else if( pending.pSmoke )
			MakeSmoke( *pending.pSmoke );
	}

	if( !m_pModel || std::none_of( m_ClientWeaponFires.begin(), m_ClientWeaponFires.end(), []( const ClientWeaponFire& fire ) { return !fire.bChangesEvent; } ) )
		return;

	const int iSequence = GetSequence();

	//As the effects: a new sequence, or the same one starting over (its frame went back).
	const bool bStarted = iSequence != m_iShotSequence || m_flFrame < m_flShotFrame;

	m_iShotSequence = iSequence;
	m_flShotFrame = m_flFrame;

	if( !bStarted )
		return;

	Shot shot;
	shot.values = EvaluateClientVariables();

	const char* const pszLabel = GetSequenceLabel( iSequence );

	const auto fire = std::find_if( m_ClientWeaponFires.begin(), m_ClientWeaponFires.end(), [ & ]( const ClientWeaponFire& fire )
		{
			return !fire.bChangesEvent && MatchesAny( fire.sequences, iSequence, pszLabel ) && ClientConditionsHold( fire.conditions, shot.values );
		} );

	if( fire == m_ClientWeaponFires.end() )
		return;

	shot.mode = fire->mode;
	shot.iMuzzleOptionAdd = fire->iMuzzleOptionAdd;
	shot.bViewModel = bViewModel;
	shot.iRightHand = iRightHand;

	//The sequence has no muzzle event of its own: the flash is the one of the model's first muzzle event.
	int iFlashEvent;
	const char* pszFlashOptions;

	if( bFlash && FindFirstMuzzleEvent( iFlashEvent, pszFlashOptions ) && !IsEffectEvent( iFlashEvent, pszFlashOptions ) )
	{
		shot.iFlashEvent = iFlashEvent;
		shot.flashOptions = pszFlashOptions;
	}

	if( fire->flDelay > 0 )
	{
		shot.flDue = flNow + fire->flDelay;
		m_PendingShots.push_back( std::move( shot ) );
	}
	else
		FireShot( shot );
}

void CStudioModelEntity::FireShot( const Shot& shot )
{
	using Mode = ClientWeaponFire::Mode;

	//The game's sample pair is weapons/dryfire_pistol.wav / dryfire_rifle.wav (precached by mp.dll sub_181875100); only pistols
	//have a "shoot empty" sequence in their view model, so it is the pistol one.
	if( shot.mode == Mode::Empty )
	{
		PlayClientSample( "weapons/dryfire_pistol.wav", 0.8f, 100, 1 );
		return;
	}

	if( shot.mode != Mode::NoMuzzle && shot.iFlashEvent != 0 )
		TriggerMuzzleFlash( shot.iFlashEvent, shot.flashOptions.c_str(), shot.bViewModel, nullptr, shot.iMuzzleOptionAdd );

	if( shot.mode == Mode::MuzzleOnly )
		return;

	const float flNow = static_cast<float>( WorldTime.GetCurrentTime() );

	//Dual weapons have one muzzle event per gun and a sound per gun: the data says which ("id").
	const auto runs = [ & ]( const ClientEvent& event )
	{
		return ( event.iMuzzleEvent < 0 || event.iMuzzleEvent == shot.iEvent ) && ClientConditionsHold( event.conditions, shot.values );
	};

	const auto wait = [ & ]( const ClientEvent& event ) -> PendingShotEvent&
	{
		PendingShotEvent pending;
		pending.flDue = flNow + event.flDelay;
		pending.iRightHand = shot.iRightHand;
		pending.values = shot.values;
		return m_PendingShotEvents.emplace_back( std::move( pending ) );
	};

	for( const auto& sound : m_ClientSounds )
	{
		if( !runs( sound ) )
			continue;

		if( sound.flDelay > 0 )
			wait( sound ).pSound = &sound;
		else
			PlayFireSound( sound, shot.values );
	}

	for( const auto& shell : m_ClientShells )
	{
		if( !runs( shell ) )
			continue;

		if( shell.flDelay > 0 )
			wait( shell ).pShell = &shell;
		else
			EjectShell( shell, shot.iRightHand );
	}

	for( const auto& smoke : m_ClientSmokes )
	{
		if( !runs( smoke ) )
			continue;

		if( smoke.flDelay > 0 )
			wait( smoke ).pSmoke = &smoke;
		else
			MakeSmoke( smoke );
	}
}

void CStudioModelEntity::PlayFireSound( const ClientSound& sound, const std::map<std::string, ClientValue>& values )
{
	int iPitch = ClientRandomLong( sound.iPitchMin, sound.iPitchMax );

	//The handler reuses a roll for the pitch (anaconda: 94 + the roll that also picks the sample).
	if( const auto add = values.find( sound.pitchAddFrom ); !sound.pitchAddFrom.empty() && add != values.end() && !add->second.bString )
		iPitch = sound.iPitchMin + static_cast<int>( add->second.flNumber );

	PlayClientSample( sound.samples[ ClientRandomLong( 0, static_cast<int>( sound.samples.size() ) - 1 ) ], sound.flVolume, iPitch, sound.iChannel );
}

float CStudioModelEntity::GetShellFrame( const ShellTempEnt& shell ) const
{
	const studiohdr_t* const pHdr = shell.pModel->GetStudioHeader();

	if( shell.iSequence < 0 || shell.iSequence >= pHdr->numseq )
		return 0.0f;

	const mstudioseqdesc_t* const pSeq = pHdr->GetSequence( shell.iSequence );
	const float flElapsed = m_flViewEffectClock - shell.flStart;
	const float flLast = static_cast<float>( std::max( 0, pSeq->numframes - 1 ) );
	const float flFrame = shell.bFollowMain ? m_flFrame : std::max( 0.0f, shell.flStartFrame + flElapsed * pSeq->fps * shell.flFrameRate );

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

		if( shell.bHidden )
			continue;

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
				if( IsEffectEvent( event.iEvent, event.pszOptions ) )
					TriggerShellEffectEvent( event.iEvent, event.pszOptions, shell );
				else
					TriggerMuzzleFlash( event.iEvent, event.pszOptions, true, &shell );
			}
			else
				HandleShellSoundEvent( event );
		}
	}
}

void CStudioModelEntity::DispatchPartEvents( const int iRightHand )
{
	for( auto& part : m_ViewModelParts )
	{
		if( !part.bEnabled || !part.pModel )
			continue;

		int iSequence = 0;
		const float flFrame = GetViewModelPartFrame( part, iSequence );
		const studiohdr_t* const pHdr = part.pModel->GetStudioHeader();

		if( iSequence < 0 || iSequence >= pHdr->numseq )
			continue;

		const bool bNew = iSequence != part.iEventSequence;
		const bool bStartedOver = !bNew && flFrame < part.flEventFrame;
		const float flFrom = ( bNew || part.flEventFrame < 0 ) ? 0.0f : part.flEventFrame;
		const bool bWrapped = flFrame < flFrom;

		part.iEventSequence = iSequence;
		part.flEventFrame = flFrame;

		part.flash.pModel = part.pModel.get();

		//The part's own data: its sequence effects (loops, sounds, sprites at the part's attachments).
		if( bNew || bStartedOver )
		{
			m_pTempEntTarget = &part.tempEnts;
			RunAttachedModelEffects( part.modelName, iSequence, iRightHand, pHdr, bStartedOver );
			m_pTempEntTarget = nullptr;
		}

		const mstudioseqdesc_t* const pSeq = pHdr->GetSequence( iSequence );
		const mstudioevent_t* const pEvents = reinterpret_cast<const mstudioevent_t*>( reinterpret_cast<const byte*>( pHdr ) + pSeq->eventindex );

		for( int i = 0; i < pSeq->numevents; ++i )
		{
			const float flEventFrame = static_cast<float>( pEvents[ i ].frame );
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
				if( IsEffectEvent( event.iEvent, event.pszOptions ) )
					TriggerShellEffectEvent( event.iEvent, event.pszOptions, part.flash );
				else
					TriggerMuzzleFlash( event.iEvent, event.pszOptions, true, &part.flash );
			}
			else
				HandleShellSoundEvent( event );
		}
	}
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

void CStudioModelEntity::LoadAttachedModelConfig( const std::string& modelName )
{
	if( !m_pModel || modelName.empty() || m_AttachedConfigs.find( modelName ) != m_AttachedConfigs.end() )
		return;

	auto& config = m_AttachedConfigs[ modelName ];
	config.model = modelName;

	//Looked up as if it were next to the main model.
	const auto modelFile = std::filesystem::u8path( m_pModel->GetFileName() ).parent_path() / std::filesystem::u8path( modelName ).filename();

	for( const auto type : { modeldata::Type::Client, modeldata::Type::Mp } )
	{
		const std::string jsonFile = modeldata::FindFile( modelFile.u8string(), type );
		util::JsonValue root;

		if( jsonFile.empty() || !modeldata::ReadFile( jsonFile, type, root ) )
			continue;

		const auto entry = modeldata::GetEntry( root, modelName, {} );

		ReadVariables( entry, modelName, jsonFile, m_ClientVariables );
		ReadEffects( entry, { m_ClientVariables, modelName, jsonFile }, config.effects );
		modeldata::AddRows( entry, type, modelName, m_DataRows );
	}
}

void CStudioModelEntity::RunAttachedModelEffects( const std::string& modelName, const int iSequence, const int iRightHand, const studiohdr_t* const pHdr, const bool bStartedOver )
{
	const auto itConfig = m_AttachedConfigs.find( modelName );

	if( itConfig == m_AttachedConfigs.end() || itConfig->second.effects.empty() || iSequence < 0 || iSequence >= pHdr->numseq )
		return;

	//The attached model's own sequence names the effects of its data.
	const char* const pszLabel = pHdr->GetSequence( iSequence )->label;
	const auto values = EvaluateClientVariables( modelName, iSequence, pszLabel );

	for( const auto& effect : itConfig->second.effects )
	{
		if( bStartedOver && !effect.bEachLoop )
			continue;

		if( !MatchesAny( effect.sequences, iSequence, pszLabel ) || !ClientConditionsHold( effect.conditions, values ) )
			continue;

		for( const auto& step : effect.steps )
		{
			if( !ClientConditionsHold( step.conditions, values ) )
				continue;

			//A delayed step runs from the entity's list, so a part's sprites (its own list) are made at once.
			if( step.flDelay > 0 && !( m_pTempEntTarget && step.type == ClientEffectStep::Type::AttachSprite ) )
				m_PendingSteps.push_back( { &step, static_cast<float>( WorldTime.GetCurrentTime() ) + step.flDelay, iRightHand } );
			else
				RunEffectStep( step, iRightHand );
		}
	}
}

void CStudioModelEntity::UpdateAttachedModels( const int iRightHand )
{
	if( std::none_of( m_Shells.begin(), m_Shells.end(), []( const ShellTempEnt& shell ) { return shell.pStep != nullptr; } ) )
		return;

	const auto values = EvaluateClientVariables();

	//Run after the loop: they can attach or remove models.
	struct Started
	{
		std::string model;
		int iSequence;
		const studiohdr_t* pHdr;
	};

	std::vector<Started> started;

	for( auto& shell : m_Shells )
	{
		if( !shell.pStep )
			continue;

		//The game's think shows and hides the model as the weapon's state changes (CBloodHunter, sub_18084AF30).
		shell.bHidden = !SteadyConditionsHold( shell.pStep->conditions, values );

		if( shell.pStep->type != ClientEffectStep::Type::AttachStandalone )
			continue;

		//The model runs by itself, whatever the weapon plays: the first state that holds.
		const auto& states = shell.pStep->states;
		const auto itState = std::find_if( states.begin(), states.end(), [ & ]( const auto& state ) { return SteadyConditionsHold( state.conditions, values ); } );

		if( itState == states.end() )
			shell.bHidden = true;

		const int iState = itState == states.end() ? -1 : static_cast<int>( itState - states.begin() );

		if( iState == shell.iState && !( iState >= 0 && itState->bFollowSequence && shell.iSequence != m_iSequence ) )
			continue;

		shell.iState = iState;

		if( iState < 0 )
			continue;

		const studiohdr_t* const pHdr = shell.pModel->GetStudioHeader();

		shell.bFollowMain = itState->bFollowSequence;
		shell.iSequence = shell.bFollowMain ? std::clamp( m_iSequence, 0, std::max( 0, pHdr->numseq - 1 ) ) : FindSequence( pHdr, itState->sequence );
		shell.iSkin = itState->iSkin;
		shell.iBody = itState->iBody;
		shell.flStartFrame = itState->flStartFrame;
		shell.flFrameRate = itState->flFrameRate;
		shell.flStart = m_flViewEffectClock;
		shell.flLastFrame = -1;	//Its events (the muzzle flash at frame 0) are dispatched from the start.

		started.push_back( { shell.pStep->path, shell.iSequence, pHdr } );
	}

	for( const auto& entry : started )
		RunAttachedModelEffects( entry.model, entry.iSequence, iRightHand, entry.pHdr );
}

void CStudioModelEntity::UpdateSequenceEffects( const int iRightHand )
{
	if( !m_pModel )
		return;

	RunSequenceEffects( iRightHand );
	UpdateAttachedModels( iRightHand );
}

void CStudioModelEntity::RunSequenceEffects( const int iRightHand )
{
	//The parts' and attached models' delayed steps wait in the same list.
	if( m_SequenceEffects.empty() && m_PendingSteps.empty() )
		return;

	const int iSequence = GetSequence();

	//The same sequence starting over (its frame went back) stands for the game sending the animation again.
	const bool bNewSequence = iSequence != m_iEffectSequence;
	const bool bStartedOver = !bNewSequence && m_flFrame < m_flEffectFrame;

	//A sprite spawner belongs to the sequence it started on (the think stops with the weapon state); an entry of the new
	//sequence starts it again.
	if( bNewSequence )
		m_bSpawner = false;

	//Delayed sprites belong to the sequence run they were scheduled in (the game's timer is re-armed by the next state).
	if( bNewSequence || bStartedOver )
		m_PendingSteps.clear();

	const float flNow = static_cast<float>( WorldTime.GetCurrentTime() );

	//cl_righthand toggled: the attach sprites are made again with the other hand's sprites (the game picks them when it
	//makes them); waiting delayed sprites take the new hand.
	const bool bHandChanged = m_iEffectHand != -1 && m_iEffectHand != iRightHand;
	m_iEffectHand = iRightHand;

	if( bHandChanged )
	{
		for( auto& pending : m_PendingSteps )
			pending.iRightHand = iRightHand;
	}

	UpdateSpawner( flNow );

	for( size_t i = 0; i < m_PendingSteps.size(); )
	{
		if( m_PendingSteps[ i ].flDue > flNow )
		{
			++i;
			continue;
		}

		const PendingEffectStep pending = m_PendingSteps[ i ];
		m_PendingSteps.erase( m_PendingSteps.begin() + i );
		RunEffectStep( *pending.pStep, pending.iRightHand );
	}

	m_flEffectFrame = m_flFrame;

	//A pick in the Weapon State tab changed on the current sequence: the game's think sends an attached model again when its state changes
	//(CBloodHunter, sub_18084AF30), so only those steps run again.
	std::vector<int> picks;
	picks.reserve( m_ClientVariables.size() );

	for( const auto& variable : m_ClientVariables )
		picks.push_back( variable.iPicked );

	const bool bPicksChanged = !bNewSequence && !bStartedOver && picks != m_EffectPicks;
	m_EffectPicks = std::move( picks );

	if( !bNewSequence && !bStartedOver && !bPicksChanged && !bHandChanged )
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

	//A partial rerun (no new sequence): picks re-send the attached models; a hand change makes the attach sprites again, a
	//delayed one only if a sprite is showing and it is not waiting already.
	const bool bPartial = !bNewSequence && !bStartedOver;
	const bool bSpritesAlive = std::any_of( m_SpriteTempEnts.begin(), m_SpriteTempEnts.end(),
		[]( const studiomdl::SpriteTempEnt& tempEnt ) { return tempEnt.bAttachEffect; } );

	//An entry that sends an attached model: the sounds of its steps run again with it (a model state change with its own sound).
	bool bModelEntry = false;

	const auto partialStep = [ & ]( const ClientEffectStep& step )
	{
		if( bPicksChanged && ( step.type == ClientEffectStep::Type::AttachModel || ( bModelEntry && step.type == ClientEffectStep::Type::Sound ) ) )
			return true;

		if( bHandChanged && step.type == ClientEffectStep::Type::AttachSprite )
		{
			if( step.flDelay <= 0 )
				return true;

			return bSpritesAlive && std::none_of( m_PendingSteps.begin(), m_PendingSteps.end(),
				[ &step ]( const PendingEffectStep& pending ) { return pending.pStep == &step; } );
		}

		return false;
	};

	for( const auto& effect : m_SequenceEffects )
	{
		if( bStartedOver && !effect.bEachLoop )
			continue;

		bModelEntry = std::any_of( effect.steps.begin(), effect.steps.end(),
			[]( const ClientEffectStep& step ) { return step.type == ClientEffectStep::Type::AttachModel; } );

		if( bPartial && std::none_of( effect.steps.begin(), effect.steps.end(), partialStep ) )
			continue;

		if( !MatchesAny( effect.sequences, iSequence, pszLabel ) )
			continue;

		if( !holds( effect.conditions ) )
			continue;

		for( const auto& step : effect.steps )
		{
			if( bPartial && !partialStep( step ) )
				continue;

			if( !holds( step.conditions ) )
				continue;

			if( step.flDelay > 0 )
				m_PendingSteps.push_back( { &step, flNow + step.flDelay, iRightHand } );
			else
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
	case ClientEffectStep::Type::AttachSprite:
		{
			const std::string& name = ( iRightHand == 0 && !step.leftHandPath.empty() ) ? step.leftHandPath : step.path;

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
				tempEnt.flDie = flTime + ( step.flLife >= 0 ? step.flLife : ATTACH_EFFECT_FOREVER );
				tempEnt.bAttachEffect = true;
				tempEnt.bOnTop = ( step.iFlags & 0x8 ) != 0;	//Flag 8, the view pass: drawn over the model, no depth test.
				tempEnt.bPersistent = ( step.iFlags & 0x10 ) != 0;

				( m_pTempEntTarget ? *m_pTempEntTarget : m_SpriteTempEnts ).push_back( tempEnt );
			}

			break;
		}

	case ClientEffectStep::Type::AttachModel:
		{
			//hw.dll sub_180910070 case 1: the entity's non-persistent attach effects (sprites and earlier models) go first,
			//then a model entity at the view origin with the view's angles plays the sequence; nothing moves it.
			studiomdl::CStudioModel* const pModel = GetShellModel( step.path );

			//"skipIfLast": nothing happens while that model is already showing.
			if( step.bSkipIfLast && pModel && std::any_of( m_Shells.begin(), m_Shells.end(),
				[ pModel ]( const ShellTempEnt& shell ) { return shell.bView && shell.pModel == pModel; } ) )
				break;

			removeAttachEffects( false );
			m_Shells.erase( std::remove_if( m_Shells.begin(), m_Shells.end(),
				[]( const ShellTempEnt& shell ) { return shell.bView && shell.pStep && shell.pStep->type == ClientEffectStep::Type::AttachModel; } ), m_Shells.end() );

			if( !pModel )
				break;

			const studiohdr_t* const pHdr = pModel->GetStudioHeader();

			SequenceSpec sequence = step.modelSequence;

			if( step.iSequenceMin >= 0 )
				sequence.iIndex = ClientRandomLong( step.iSequenceMin, step.iSequenceMax );

			ShellTempEnt tempEnt;
			tempEnt.pModel = pModel;
			tempEnt.bView = true;
			tempEnt.bPlaced = true;
			tempEnt.pStep = &step;
			tempEnt.iSequence = FindSequence( pHdr, sequence );
			tempEnt.flStart = m_flViewEffectClock;
			tempEnt.flFrameRate = step.flFrameRate;
			tempEnt.flDie = flTime + ( step.flLife >= 0 ? step.flLife : ATTACH_EFFECT_FOREVER );

			m_Shells.push_back( tempEnt );
			RunAttachedModelEffects( step.path, tempEnt.iSequence, iRightHand, pHdr );
			break;
		}

	case ClientEffectStep::Type::AttachStandalone:
		{
			//It stays while the weapon's sequences change; UpdateAttachedModels puts it in its state.
			if( std::any_of( m_Shells.begin(), m_Shells.end(), [ &step ]( const ShellTempEnt& shell ) { return shell.pStep == &step; } ) )
				break;

			studiomdl::CStudioModel* const pModel = GetShellModel( step.path );

			if( !pModel )
				break;

			ShellTempEnt tempEnt;
			tempEnt.pModel = pModel;
			tempEnt.bView = true;
			tempEnt.bPlaced = true;
			tempEnt.bHidden = true;
			tempEnt.pStep = &step;
			tempEnt.flDie = flTime + ( step.flLife >= 0 ? step.flLife : ATTACH_EFFECT_FOREVER );

			m_Shells.push_back( tempEnt );
			break;
		}

	case ClientEffectStep::Type::RemoveSprites:
		removeAttachEffects( step.bRemoveAll );
		break;

	case ClientEffectStep::Type::LoopSound:
		{
			const std::string& sample = step.samples.front();

			auto loop = std::find_if( m_Loops.begin(), m_Loops.end(),
				[ & ]( const Loop& loop ) { return loop.iChannel == step.iChannel && loop.sample == sample; } );

			if( loop != m_Loops.end() && step.bNoCutting )
				break;

			//sub_180F55D10 stores the sample and interval; then vfunc +1192 stops the sample and +1176 sets the next play time to
			//now.
			StopClientSample( sample, step.iChannel );

			if( loop == m_Loops.end() )
				loop = m_Loops.emplace( m_Loops.end() );

			*loop = Loop{ sample, step.iChannel, step.flInterval, step.flVolume, step.iPitchMin, step.iPitchMax, flTime };
			break;
		}

	case ClientEffectStep::Type::StopSound:
		{
			//The samples on that channel wherever they play from (mdl events too), and their timers.
			if( step.samples.empty() )
				StopClientSample( {}, step.iChannel );

			for( const auto& sample : step.samples )
				StopClientSample( sample, step.iChannel );

			m_Loops.erase( std::remove_if( m_Loops.begin(), m_Loops.end(), [ &step ]( const Loop& loop )
				{
					return loop.iChannel == step.iChannel
						&& ( step.samples.empty() || std::find( step.samples.begin(), step.samples.end(), loop.sample ) != step.samples.end() );
				} ), m_Loops.end() );
			break;
		}

	case ClientEffectStep::Type::Spawner:
		{
			m_Spawner = step;
			m_bSpawner = !step.spawnSets.empty() && !step.spawnSprites.empty();
			m_flSpawnerNext = flTime;
			m_iSpawnerSet = 0;
			break;
		}

	case ClientEffectStep::Type::Sound:
		{
			if( step.samples.empty() )
				break;

			const std::string& sample = step.samples[ std::rand() % step.samples.size() ];

			PlayClientSample( sample, step.flVolume, ClientRandomLong( step.iPitchMin, step.iPitchMax ), step.iChannel );
			break;
		}
	}
}

void CStudioModelEntity::UpdateSpawner( const float flTime )
{
	if( !m_bSpawner || flTime < m_flSpawnerNext )
		return;

	//The weapon's think makes the next set once its timer is up and restarts the timer from now (sub_18087B430).
	m_flSpawnerNext = flTime + m_Spawner.flInterval;

	const auto& set = m_Spawner.spawnSets[ m_iSpawnerSet % m_Spawner.spawnSets.size() ];
	++m_iSpawnerSet;

	for( const auto& entry : set )
	{
		sprite::msprite_t* const pSprite = GetEffectSprite( m_Spawner.spawnSprites[ std::rand() % m_Spawner.spawnSprites.size() ] );

		if( !pSprite || pSprite->numframes <= 0 )
			continue;

		studiomdl::SpriteTempEnt tempEnt;

		tempEnt.pSprite = pSprite;
		//One of the attachments each time (the m134hero vapour: 4 + RandomLong(0, 2)).
		const auto pick = []( const std::vector<int>& list ) { return list.empty() ? -1 : list[ ClientRandomLong( 0, static_cast<int>( list.size() ) - 1 ) ]; };
		const int iAttachment = pick( entry.attachments );

		tempEnt.iAttachment = iAttachment;
		//"endAttachment" (the second point of the wing bone) is where the sprite travels to over its life; without it the sprite stays on its attachment.
		tempEnt.iFollowAttachment = iAttachment;
		tempEnt.iEndAttachment = pick( entry.endAttachments );
		tempEnt.flScale = entry.flScale;
		tempEnt.flFrameRate = m_Spawner.flFrameRate;
		tempEnt.bAnimate = true;
		tempEnt.bLoop = true;
		tempEnt.flAmount = 100.0f / 255.0f;
		tempEnt.flDie = flTime + m_Spawner.flLife;
		tempEnt.bAttachEffect = true;
		tempEnt.flAlphaLife = m_Spawner.flLife;

		//sub_1809888F0( min, max ): the sprite's own growth rate.
		const float flRandom = static_cast<float>( std::rand() ) / static_cast<float>( RAND_MAX );
		tempEnt.flGrow = m_Spawner.flGrowMin + ( m_Spawner.flGrowMax - m_Spawner.flGrowMin ) * flRandom;

		m_SpriteTempEnts.push_back( tempEnt );
	}
}

void CStudioModelEntity::UpdateLoopSounds( const float flTime )
{
	for( auto& loop : m_Loops )
	{
		if( flTime < loop.flNext )
			continue;

		const int iPitch = ClientRandomLong( loop.iPitchMin, loop.iPitchMax );
		float flInterval = loop.flInterval;

		if( flInterval <= 0 )
		{
			//The sample's length at the pitch it plays at. An unreadable sample is tried again once a second.
			const float flDuration = GetClientSampleDuration( loop.sample );
			flInterval = flDuration > 0 ? flDuration * 100.0f / std::max( 1, iPitch ) : 1.0f;
		}

		loop.flNext = flTime + flInterval;

		PlayClientSample( loop.sample, loop.flVolume, iPitch, loop.iChannel );
	}
}

void CStudioModelEntity::ClearClientEffects()
{
	for( const auto& loop : m_Loops )
		StopClientSample( loop.sample, loop.iChannel );

	m_Loops.clear();
	m_PendingShots.clear();
	m_PendingShotEvents.clear();
	m_bSpawner = false;

	m_Shells.clear();
	m_flShellTime = -1;
	m_iNumAttachmentOrigins = 0;

	m_iEffectSequence = -1;
	m_PendingSteps.clear();
	m_LastSkipSprite.clear();

	m_SpriteTempEnts.erase( std::remove_if( m_SpriteTempEnts.begin(), m_SpriteTempEnts.end(),
		[]( const studiomdl::SpriteTempEnt& tempEnt ) { return tempEnt.bAttachEffect; } ), m_SpriteTempEnts.end() );

	for( auto& part : m_ViewModelParts )
	{
		part.tempEnts.clear();
		part.flash.bMuzzleFlash = false;
		part.iEventSequence = -1;
		part.flEventFrame = -1;
	}
}

void CStudioModelEntity::TriggerMuzzleFlash( const int iEvent, const char* const pszOptions, const bool bViewModel, ShellTempEnt* const pShell, const int iOptionAdd )
{
	if( !IsMuzzleEvent( iEvent ) )
		return;

	//client.dll HUD_StudioEvent: atoi( option ), + 10000 for the view entity, + the per weapon id offset.
	const int iOption = atoi( pszOptions ? pszOptions : "" ) + ( bViewModel ? 10000 : 0 ) + iOptionAdd;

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
		pShell->bFlashAnimate = false;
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

void CStudioModelEntity::TriggerShellEffectEvent( const int iEvent, const char* const pszOptions, ShellTempEnt& shell )
{
	const CEffectEventInfo info = ParseEffectEvent( pszOptions );

	if( info.iSprite < 1 || info.iSprite > 1024 )
		return;

	sprite::msprite_t* const pSprite = GetMuzzleSprite( info.iSprite - 1 );

	if( !pSprite || pSprite->numframes <= 0 )
		return;

	//Drawn by the attached model's own flash slot, at its own attachment (event - 5000) / 10.
	shell.muzzleFlash.pSprite = pSprite;
	shell.muzzleFlash.iAttachment = ( iEvent - 5000 ) / 10;
	shell.muzzleFlash.flScale = info.flScale;
	shell.muzzleFlash.iFrame = info.bRandomFrame ? std::rand() % pSprite->numframes : 0;
	shell.muzzleFlash.flRoll = info.iRoll == 1 ? static_cast<float>( std::rand() % 21 ) : ( info.iRoll == 2 ? static_cast<float>( std::rand() % 360 ) : 0.0f );

	shell.bMuzzleFlash = true;
	shell.bMuzzleFlashDrawn = false;
	shell.bFlashAnimate = info.bAnimate;
	shell.bFlashLoop = info.bLoop;
	shell.flFlashStart = static_cast<float>( WorldTime.GetCurrentTime() );
	shell.flFlashRate = static_cast<float>( info.iFrameRate );
	shell.flFlashLife = info.flLife;

	//As the weapon's own effect events: a play-once animation with a life of 998 s or more lasts as long as its frames.
	if( info.bAnimate && !info.bLoop && info.flLife >= 998.0f && info.iFrameRate != 0 )
		shell.flFlashLife = static_cast<float>( pSprite->numframes ) / static_cast<float>( info.iFrameRate );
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
*	Reads one of a part's "states". "sequence": index or label. -1 for sequence, skin and body follows the main model,
*	default 0.
*/
void ParseViewModelPartState( const util::JsonValue& item, const studiohdr_t* pHdr, const std::string& partFile,
	CStudioModelEntity::ViewModelPartState& state )
{
	state.name = item.GetString( "name" );
	state.note = item.GetString( "note" );

	if( const auto& sequence = item.Get( "sequence" ); sequence.IsString() )
	{
		state.iSequence = FindSequenceByName( pHdr, sequence.AsString() );

		if( state.iSequence == -2 )
		{
			Warning( "View model part '%s': no sequence \"%s\", using 0\n", partFile.c_str(), sequence.AsString().c_str() );
			state.iSequence = 0;
		}
	}
	else if( sequence.IsNumber() )
		state.iSequence = sequence.AsInt();

	state.iSkin = item.GetInt( "skin", 0 );
	state.iBodygroup = item.GetInt( "body", 0 );
	state.flFrame = item.GetFloat( "startFrame", 0.0f );
	state.flFrameRate = item.GetFloat( "frameRate", 1.0f );
}

//What the entries of "events" have in common.
void ReadEvent( const util::JsonValue& item, const ReadContext& context, CStudioModelEntity::ClientEvent& event )
{
	event.eventName = item.GetString( "name" );
	event.iMuzzleEvent = item.GetInt( "id", -1 );
	event.flDelay = item.GetFloat( "delay", 0.0f );
	ReadConditions( item, context, event.conditions );
}

//A value for the right hand, or [ cl_righthand 0, other values ].
void ReadHandPair( const util::JsonValue& value, float ( &pair )[ 2 ] )
{
	if( value.IsNumber() )
		pair[ 0 ] = pair[ 1 ] = value.AsFloat();
	else if( value.IsArray() && value.AsArray().size() >= 2 )
	{
		pair[ 0 ] = value.AsArray()[ 0 ].AsFloat();
		pair[ 1 ] = value.AsArray()[ 1 ].AsFloat();
	}
}

void ReadColor( const util::JsonValue& value, float ( &color )[ 3 ] )
{
	if( !value.IsArray() || value.AsArray().size() < 3 )
		return;

	for( size_t i = 0; i < 3; ++i )
		color[ i ] = value.AsArray()[ i ].AsFloat( 255.0f );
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

void CStudioModelEntity::LoadDataFiles()
{
	m_ClientData = util::JsonValue();
	m_ServerData = util::JsonValue();
	m_EngineData = util::JsonValue();

	m_ClientConfigFile.clear();
	m_ClientConfigWeapon.clear();
	m_ClientConfigSource.clear();
	m_ServerConfigFile.clear();
	m_ServerConfigSource.clear();
	m_EngineConfigFile.clear();
	m_EngineConfigSource.clear();

	if( !m_pModel )
		return;

	const auto load = [ this ]( const modeldata::Type type, util::JsonValue& root, std::string& file, std::string& source )
	{
		const std::string jsonFile = modeldata::FindFile( m_pModel->GetFileName(), type );

		if( jsonFile.empty() )
			return;

		util::JsonValue data;

		if( !modeldata::ReadFile( jsonFile, type, data ) )
			return;

		root = std::move( data );
		file = jsonFile;
		source = root.Get( "metadata" ).GetString( "note" );

		Message( "Loaded %s data from '%s'\n", modeldata::GetTypeName( type ), jsonFile.c_str() );
	};

	load( modeldata::Type::Client, m_ClientData, m_ClientConfigFile, m_ClientConfigSource );
	load( modeldata::Type::Mp, m_ServerData, m_ServerConfigFile, m_ServerConfigSource );
	load( modeldata::Type::Hw, m_EngineData, m_EngineConfigFile, m_EngineConfigSource );
}

void CStudioModelEntity::LoadModelData()
{
	//First: the run-time lists point into what is cleared below.
	ClearClientEffects();

	m_ViewModelParts.clear();
	m_ClientSounds.clear();
	m_ClientShells.clear();
	m_ClientSmokes.clear();
	m_ClientWeaponFires.clear();
	m_ClientVariables.clear();
	m_ClientBodyPartTints.clear();
	m_ClientBodyPartScrolls.clear();
	m_SequenceEffects.clear();
	m_AttachedConfigs.clear();
	m_DataRows.clear();
	m_EffectPicks.clear();

	m_iShotSequence = -1;
	m_flBodyPartTintAmount.fill( 0.0f );
	m_flBodyPartTintTime = -1;
	m_bMuzzleFlash = false;
	m_BodyPartUVScroll = {};

	for( auto& note : m_BodyPartUVScrollNotes )
		note.clear();

	m_ClientConfigWeapon.clear();

	if( !m_pModel )
		return;

	struct Source
	{
		modeldata::Type type;
		util::JsonValue entry;
		const std::string& jsonFile;
	};

	const std::string& modelFileName = m_pModel->GetFileName();
	const std::string variantPath = GetVariantPath();

	//Lists combine both files' entries, the client's first.
	const Source sources[] =
	{
		{ modeldata::Type::Client, modeldata::GetEntry( m_ClientData, modelFileName, variantPath ), m_ClientConfigFile },
		{ modeldata::Type::Mp, modeldata::GetEntry( m_ServerData, modelFileName, variantPath ), m_ServerConfigFile }
	};

	m_ClientConfigWeapon = sources[ 0 ].entry.GetString( "note" );

	//The game path the data gives the model, for display.
	const std::string gamePath = !variantPath.empty() ? variantPath : "models/" + std::filesystem::u8path( modelFileName ).filename().u8string();

	//All variables first: the "when" tests look them up.
	for( const auto& source : sources )
		ReadVariables( source.entry, {}, source.jsonFile, m_ClientVariables );

	for( const auto& source : sources )
	{
		const ReadContext context{ m_ClientVariables, {}, source.jsonFile };
		const char* const pszFile = source.jsonFile.c_str();

		for( const auto& item : ReadList( source.entry, "events" ) )
		{
			const std::string type = item.GetString( "type" );

			if( type == "sound" )
			{
				ClientSound sound;
				ReadEvent( item, context, sound );
				sound.samples = ReadPaths( item );
				sound.iChannel = item.GetInt( "channel", 0 );
				sound.flVolume = item.GetFloat( "volume", 1.0f );
				ReadRange( item.Get( "pitch" ), sound.iPitchMin, sound.iPitchMax );
				sound.pitchAddFrom = item.GetString( "pitchAddFrom" );

				if( !sound.samples.empty() )
					m_ClientSounds.push_back( std::move( sound ) );
			}
			else if( type == "shell" )
			{
				ClientShell shell;
				ReadEvent( item, context, shell );
				shell.models = ReadPaths( item );
				shell.iAttachment = item.GetInt( "attachment", 1 );
				shell.bShotgun = item.GetInt( "mode", 0 ) == 1;
				shell.flSpinScale = item.GetFloat( "spinScale", 1.0f );
				shell.flVelocityScale = item.GetFloat( "velocityScale", 1.0f );
				shell.flUpAdd = item.GetFloat( "upAdd", 0.0f );
				ReadHandPair( item.Get( "side" ), shell.flSide );

				float flRoll[ 2 ] = { 0, 0 };
				ReadHandPair( item.Get( "roll" ), flRoll );
				shell.iRoll[ 0 ] = static_cast<int>( flRoll[ 0 ] );
				shell.iRoll[ 1 ] = static_cast<int>( flRoll[ 1 ] );

				if( !shell.models.empty() )
					m_ClientShells.push_back( std::move( shell ) );
			}
			else if( type == "smoke" )
			{
				ClientSmoke smoke;
				ReadEvent( item, context, smoke );
				smoke.iAttachment = item.GetInt( "attachment", 0 );
				smoke.bObeyCvar = item.GetBool( "obeyCvar", true );
				smoke.flForward = item.GetFloat( "forwardPos", 0.0f );
				smoke.bRandomScale = item.HasKey( "randomSizeScale" );
				ReadRange( item.Get( "randomSizeScale" ), smoke.flRandomScale[ 0 ], smoke.flRandomScale[ 1 ] );

				for( const auto& step : ReadList( item, "steps" ) )
				{
					ClientSmokePuff puff;
					puff.iType = step.GetInt( "mode", 3 );
					puff.iSpeed = step.GetInt( "forwardSpeed", 0 );
					puff.flScale = step.GetFloat( "sizeScale", 1.0f );
					puff.flFrameRate = step.GetFloat( "fps", 10.0f );
					puff.bWind = step.GetBool( "simulateWind", false );
					puff.flForwardVelocity = step.GetFloat( "forwardVelocity", 0.0f );

					float flColor[ 3 ] = { 255, 255, 255 };
					ReadColor( step.Get( "colorTint" ), flColor );
					puff.vecColor = glm::vec3( flColor[ 0 ], flColor[ 1 ], flColor[ 2 ] );

					smoke.puffs.push_back( puff );
				}

				if( !smoke.puffs.empty() )
					m_ClientSmokes.push_back( std::move( smoke ) );
			}
			else if( type == "weaponFire" )
			{
				const int iMode = item.GetInt( "mode", 0 );

				if( iMode < 0 || iMode > 3 )
				{
					Warning( "'%s': unknown weaponFire mode %d\n", pszFile, iMode );
					continue;
				}

				ClientWeaponFire fire;
				fire.mode = static_cast<ClientWeaponFire::Mode>( iMode );
				fire.sequences = ReadSequences( item );
				fire.flDelay = item.GetFloat( "delay", 0.0f );
				fire.iMuzzleEvent = item.GetInt( "id", -1 );
				fire.iEventIndex = item.GetInt( "overrideEventIndex", -1 );
				fire.iMuzzleOptionAdd = item.GetInt( "muzzleOptionAdd", 0 );
				fire.bChangesEvent = item.Get( "id" ).IsNumber() || item.Get( "overrideEventIndex" ).IsNumber();
				ReadConditions( item, context, fire.conditions );

				m_ClientWeaponFires.push_back( std::move( fire ) );
			}
			else
				Warning( "'%s': unknown event type \"%s\"\n", pszFile, type.c_str() );
		}

		for( const auto& item : ReadList( source.entry, "bodypartEffects" ) )
		{
			const std::string type = item.GetString( "type" );
			const int iBodyPart = item.GetInt( "bodypart", -1 );

			if( iBodyPart < 0 || iBodyPart >= studiomdl::MAX_UVSCROLL_BODYPARTS )
			{
				Warning( "'%s': bodypart %d of a bodypart effect is out of range\n", pszFile, iBodyPart );
				continue;
			}

			if( type == "uvScroll" )
			{
				studiomdl::BodyPartUVScroll speed;
				speed.iU = item.GetInt( "u", 0 );
				speed.iV = item.GetInt( "v", 0 );

				m_BodyPartUVScrollNotes[ iBodyPart ] = item.GetString( "note" );

				if( item.HasKey( "when" ) )
				{
					ClientBodyPartScroll scroll;
					scroll.iBodyPart = iBodyPart;
					scroll.speed = speed;
					ReadConditions( item, context, scroll.conditions );
					m_ClientBodyPartScrolls.push_back( std::move( scroll ) );
				}
				else
					m_BodyPartUVScroll[ iBodyPart ] = speed;
			}
			else if( type == "tint" )
			{
				float flColor[ 3 ] = { 255, 255, 255 };
				ReadColor( item.Get( "color" ), flColor );

				ClientBodyPartTint tint;
				tint.iBodyPart = iBodyPart;
				tint.color.r = flColor[ 0 ] / 255.0f;
				tint.color.g = flColor[ 1 ] / 255.0f;
				tint.color.b = flColor[ 2 ] / 255.0f;
				tint.flTarget = item.GetFloat( "target", 0.0f );
				tint.flSpeed = item.GetFloat( "speed", 1.0f );
				ReadConditions( item, context, tint.conditions );
				m_ClientBodyPartTints.push_back( std::move( tint ) );
			}
			else
				Warning( "'%s': unknown bodypart effect type \"%s\"\n", pszFile, type.c_str() );
		}

		ReadEffects( source.entry, context, m_SequenceEffects );
		modeldata::AddRows( source.entry, source.type, gamePath, m_DataRows );
	}

	for( const auto& source : sources )
		ReadViewModelParts( source.entry, source.jsonFile );

	//The attached models' own data.
	for( const auto& effect : m_SequenceEffects )
	{
		for( const auto& step : effect.steps )
		{
			if( step.type == ClientEffectStep::Type::AttachModel || step.type == ClientEffectStep::Type::AttachStandalone )
				LoadAttachedModelConfig( step.path );
		}
	}

	UpdateGameIdVariable();
}

void CStudioModelEntity::ReadViewModelParts( const util::JsonValue& entry, const std::string& jsonFile )
{
	for( const auto& item : ReadList( entry, "viewModelParts" ) )
	{
		const std::string partName = modeldata::ToGamePath( item.GetString( "path" ) );

		if( partName.empty() )
		{
			Warning( "'%s': view model part without a \"path\"\n", jsonFile.c_str() );
			continue;
		}

		const std::string partFile = ResolveViewModelPartFile( m_pModel->GetFileName(), partName );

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

		for( const auto& stateItem : ReadList( item, "states" ) )
		{
			ViewModelPartState state;
			ParseViewModelPartState( stateItem, pHdr, partFile, state );

			if( state.name.empty() )
				state.name = "State " + std::to_string( part.states.size() );

			//The first one is the default unless another says so.
			if( part.states.empty() || stateItem.GetBool( "isDefault", false ) )
				part.iState = static_cast<int>( part.states.size() );

			part.states.emplace_back( std::move( state ) );
		}

		if( part.iState >= 0 )
			part.current = part.states[ part.iState ];

		part.flStartTime = m_flViewEffectClock;

		Message( "Loaded view model part '%s'\n", partFile.c_str() );

		LoadViewModelPartPaintConfig( part );
		LoadAttachedModelConfig( part.modelName );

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
	LoadAttachedModelConfig( part.modelName );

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
	{
		auto& part = m_ViewModelParts[ uiIndex ];

		part.flStartTime = m_flViewEffectClock;
		part.iEventSequence = -1;	//Its events and effects start over.
		part.flEventFrame = -1;
	}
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

void CStudioModelEntity::SetModel( studiomdl::CStudioModel* pModel )
{
	//TODO: release old model.
	m_pModel = pModel;

	m_EnvMapPreviews.clear();

	m_iEngineSkinModel = -1;
	m_EngineSkinTextures.clear();

	LoadDataFiles();
	LoadVariants();
	LoadModelData();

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
	m_PendingSteps.clear();
	m_iShotSequence = -1;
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
