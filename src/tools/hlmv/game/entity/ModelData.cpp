#include <algorithm>
#include <cctype>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <sstream>

#include "shared/Logging.h"

#include "filesystem/DataLookup.h"

#include "ModelData.h"

namespace modeldata
{
namespace
{
constexpr int LAYOUT_VERSION = 1;

const char* GetDirectory( const Type type )
{
	switch( type )
	{
	case Type::Hw:	return "engines";
	case Type::Mp:	return "servers";
	default:		return "clients";
	}
}

const char* GetExtension( const Type type )
{
	switch( type )
	{
	case Type::Hw:	return ".engine.json";
	case Type::Mp:	return ".server.json";
	default:		return ".client.json";
	}
}

//"a, b" for a list, the text of a single value without quotes.
std::string ListText( const util::JsonValue& value )
{
	if( value.IsString() )
		return value.AsString();

	if( !value.IsArray() )
		return ToText( value );

	std::string text;

	for( const auto& item : value.AsArray() )
		text += ( text.empty() ? "" : ", " ) + ListText( item );

	return text;
}

//The keys shown in columns of their own.
bool IsColumnKey( const std::string& key )
{
	return key == "note" || key == "when" || key == "type" || key == "id" || key == "sequence" || key == "overrideEventIndex";
}

//The name of a "mode" number, by the kind of entry that has it (null when unknown).
const char* ModeName( const std::string& type, const std::string& attachType, const bool bEffect, const int iMode )
{
	static const char* const SOUND_EFFECT[] = { "once", "repeat", "stop" };
	static const char* const SHELL[] = { "shell", "shotgun shell" };
	static const char* const PUFF[] = { "black smoke (to scale 9)", "black smoke (to scale 1)", "wall puff", "pistol smoke", "rifle smoke" };
	static const char* const WEAPON_FIRE[] = { "normal", "flash only", "shot without flash", "empty sound" };
	static const char* const SPRITE_REMOVE[] = { "all", "non-persistent" };

	const auto pick = [ iMode ]( const auto& names ) -> const char*
	{
		return iMode >= 0 && static_cast<size_t>( iMode ) < std::size( names ) ? names[ iMode ] : nullptr;
	};

	if( bEffect && type == "sound" )
		return pick( SOUND_EFFECT );

	if( bEffect && type == "attach" && attachType == "spriteRemove" )
		return pick( SPRITE_REMOVE );

	if( !bEffect && type == "shell" )
		return pick( SHELL );

	if( !bEffect && type == "puff" )
		return pick( PUFF );

	if( !bEffect && type == "weaponFire" )
		return pick( WEAPON_FIRE );

	return nullptr;
}

//The name of a number the json uses as a choice: a "mode", or a sound's "channel" (CHAN_*). Null when it has none.
const char* ValueName( const std::string& key, const std::string& type, const std::string& attachType, const bool bEffect, const util::JsonValue& value )
{
	if( !value.IsNumber() )
		return nullptr;

	if( key == "mode" )
		return ModeName( type, attachType, bEffect, value.AsInt() );

	if( key == "channel" && type == "sound" )
	{
		static const char* const CHANNEL[] = { "auto", "weapon", "voice", "item", "body", "stream", "static" };

		const int iChannel = value.AsInt();
		return iChannel >= 0 && static_cast<size_t>( iChannel ) < std::size( CHANNEL ) ? CHANNEL[ iChannel ] : nullptr;
	}

	return nullptr;
}

//A value as text, with every "mode" and sound "channel" of the entry (or of a step in it) named. Unknown numbers stay numbers.
std::string ValueText( const util::JsonValue& value, const std::string& type, const std::string& attachType, const bool bEffect )
{
	if( value.IsArray() )
	{
		std::string text;

		for( const auto& item : value.AsArray() )
			text += ( text.empty() ? "" : ", " ) + ValueText( item, type, attachType, bEffect );

		return "[" + text + "]";
	}

	if( !value.IsObject() )
		return ToText( value );

	//A step inside the value (a smoke event's puffs) names its own type.
	const std::string itemType = value.Get( "type" ).IsString() ? value.GetString( "type" ) : type;
	std::string text;

	for( const auto& [ key, item ] : value.AsObject() )
	{
		std::string itemText;

		//A "when" tests variables (one may be named mode): shown as written.
		if( key == "when" )
			itemText = ToText( item );
		else if( const char* pszName = ValueName( key, itemType, value.GetString( "attachType" ), bEffect, item ) )
			itemText = pszName;

		text += ( text.empty() ? "" : ", " ) + key + ": " + ( itemText.empty() ? ValueText( item, itemType, attachType, bEffect ) : itemText );
	}

	return "{ " + text + " }";
}

std::string DetailsText( const util::JsonValue& step, const bool bEffect )
{
	std::string text;

	const std::string type = step.GetString( "type" );
	const std::string attachType = step.GetString( "attachType" );

	const auto add = [ & ]( const std::string& key, const util::JsonValue& value )
	{
		std::string valueText;

		if( key == "path" )
			valueText = ListText( value );
		else if( const char* pszName = ValueName( key, type, attachType, bEffect, value ) )
			valueText = pszName;
		else
			valueText = ValueText( value, type, attachType, bEffect );

		text += ( text.empty() ? "" : "; " ) + key + ": " + valueText;
	};

	if( step.HasKey( "path" ) )
		add( "path", step.Get( "path" ) );

	for( const auto& [ key, value ] : step.AsObject() )
	{
		//An attached model's "sequence" is the one it plays.
		if( key != "path" && ( !IsColumnKey( key ) || ( bEffect && key == "sequence" ) ) )
			add( key, value );
	}

	return text;
}

std::string WhenText( const util::JsonValue& item )
{
	return item.HasKey( "when" ) ? ToText( item.Get( "when" ) ) : std::string();
}
}

const char* GetTypeName( const Type type )
{
	switch( type )
	{
	case Type::Hw:	return "hw";
	case Type::Mp:	return "mp";
	default:		return "client";
	}
}

std::string ToGamePath( std::string path )
{
	std::replace( path.begin(), path.end(), '\\', '/' );
	return path;
}

std::string GetPathKey( const std::string& path )
{
	std::string key = ToGamePath( path );
	key.erase( 0, key.rfind( '/' ) + 1 );
	std::transform( key.begin(), key.end(), key.begin(), []( const unsigned char c ) { return static_cast<char>( std::tolower( c ) ); } );
	return key;
}

bool ReadFile( const std::string& fileName, const Type type, util::JsonValue& root )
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

	if( !root.IsObject() || !root.Get( "metadata" ).IsObject() )
	{
		Warning( "'%s': no \"metadata\" (an older layout?); not used\n", fileName.c_str() );
		return false;
	}

	const auto& metadata = root.Get( "metadata" );

	if( const int iVersion = metadata.GetInt( "version", 0 ); iVersion != LAYOUT_VERSION )
	{
		Warning( "'%s': version %d, expected %d; not used\n", fileName.c_str(), iVersion, LAYOUT_VERSION );
		return false;
	}

	if( const std::string typeName = metadata.GetString( "type" ); typeName != GetTypeName( type ) )
	{
		Warning( "'%s': type \"%s\", expected \"%s\"; not used\n", fileName.c_str(), typeName.c_str(), GetTypeName( type ) );
		return false;
	}

	return true;
}

std::string FindFile( const std::string& modelFileName, const Type type )
{
	const auto modelPath = std::filesystem::u8path( modelFileName );
	const auto fileName = std::filesystem::u8path( modelPath.stem().u8string() + GetExtension( type ) );

	std::error_code error;

	if( !filesystem::IsOpenedFromArchives( modelFileName ) )
	{
		if( const auto local = modelPath.parent_path() / fileName; std::filesystem::is_regular_file( local, error ) )
			return local.u8string();
	}

	if( const auto shared = filesystem::GetCsomvDataDir() / GetDirectory( type ) / fileName; std::filesystem::is_regular_file( shared, error ) )
		return shared.u8string();

	return {};
}

const util::JsonValue* FindModel( const util::JsonValue& root, const std::string& modelPath )
{
	if( modelPath.empty() || !root.Get( "models" ).IsObject() )
		return nullptr;

	const std::string key = GetPathKey( modelPath );

	for( const auto& [ path, entry ] : root.Get( "models" ).AsObject() )
	{
		if( entry.IsObject() && GetPathKey( path ) == key )
			return &entry;
	}

	return nullptr;
}

util::JsonValue GetEntry( const util::JsonValue& root, const std::string& basePath, const std::string& variantPath )
{
	util::JsonValue::Object result;

	if( const auto pBase = FindModel( root, basePath ) )
	{
		//The model itself can be a variant of another one in the same file.
		if( const auto pParent = FindModel( root, pBase->GetString( "basePath" ) ); pParent && pParent != pBase )
			result = pParent->AsObject();

		for( const auto& [ key, value ] : pBase->AsObject() )
			result[ key ] = value;
	}

	if( const auto pVariant = FindModel( root, variantPath ) )
	{
		for( const auto& [ key, value ] : pVariant->AsObject() )
			result[ key ] = value;
	}

	return util::JsonValue( std::move( result ) );
}

bool HasOwnSettings( const util::JsonValue& root, const std::string& variantPath )
{
	const auto pVariant = FindModel( root, variantPath );

	return pVariant && std::any_of( pVariant->AsObject().begin(), pVariant->AsObject().end(), []( const auto& entry )
		{
			return entry.first != "note" && entry.first != "basePath" && entry.first != "gameId" && entry.first != "texturePrefix";
		} );
}

void AddToSet( const util::JsonValue& entry, const std::string& key, std::vector<int>& values )
{
	if( !entry.Get( key ).IsArray() )
		return;

	for( const auto& value : entry.Get( key ).AsArray() )
	{
		if( value.IsNumber() && std::find( values.begin(), values.end(), value.AsInt() ) == values.end() )
			values.push_back( value.AsInt() );
	}
}

std::string ToText( const util::JsonValue& value )
{
	switch( value.GetType() )
	{
	case util::JsonType::Bool:		return value.AsBool() ? "true" : "false";
	case util::JsonType::String:	return "\"" + value.AsString() + "\"";

	case util::JsonType::Number:
		{
			char szBuffer[ 64 ];
			snprintf( szBuffer, sizeof( szBuffer ), "%g", value.AsDouble() );

			//%g keeps 6 digits: enough for the settings, not for a whole number like 200004000.
			if( const double flNumber = value.AsDouble(); flNumber == static_cast<double>( static_cast<long long>( flNumber ) ) )
				snprintf( szBuffer, sizeof( szBuffer ), "%lld", static_cast<long long>( flNumber ) );

			return szBuffer;
		}

	case util::JsonType::Array:
		{
			std::string text;

			for( const auto& item : value.AsArray() )
				text += ( text.empty() ? "" : ", " ) + ToText( item );

			return "[" + text + "]";
		}

	case util::JsonType::Object:
		{
			std::string text;

			for( const auto& [ key, item ] : value.AsObject() )
				text += ( text.empty() ? "" : ", " ) + key + ": " + ToText( item );

			return "{ " + text + " }";
		}

	default: return "null";
	}
}

void AddRows( const util::JsonValue& entry, const Type type, const std::string& modelPath, std::vector<Row>& rows )
{
	if( entry.Get( "events" ).IsArray() )
	{
		for( const auto& item : entry.Get( "events" ).AsArray() )
		{
			if( !item.IsObject() )
				continue;

			Row row;
			row.source = GetTypeName( type );
			row.model = modelPath;
			row.when = WhenText( item );
			row.action = item.GetString( "type" );
			row.details = DetailsText( item, false );
			row.note = item.GetString( "note" );

			if( item.GetString( "type" ) == "weaponFire" )
			{
				row.trigger = ListText( item.Get( "sequence" ) );

				if( item.HasKey( "overrideEventIndex" ) )
					row.trigger += ", event #" + std::to_string( item.GetInt( "overrideEventIndex" ) );
				else if( item.HasKey( "id" ) )
					row.trigger += item.GetInt( "id" ) < 0 ? std::string( ", muzzle events" ) : ", event " + std::to_string( item.GetInt( "id" ) );
				else
					row.trigger += ", start";
			}
			else
				row.trigger = item.GetInt( "id", -1 ) < 0 ? std::string( "any shot" ) : "shot, event " + std::to_string( item.GetInt( "id" ) );

			rows.push_back( std::move( row ) );
		}
	}

	if( entry.Get( "effects" ).IsArray() )
	{
		for( const auto& effect : entry.Get( "effects" ).AsArray() )
		{
			if( !effect.IsObject() || !effect.Get( "steps" ).IsArray() )
				continue;

			for( const auto& step : effect.Get( "steps" ).AsArray() )
			{
				if( !step.IsObject() )
					continue;

				Row row;
				row.source = GetTypeName( type );
				row.model = modelPath;
				row.trigger = ListText( effect.Get( "sequence" ) ) + ( effect.GetBool( "eachSequenceLoop" ) ? " (each loop)" : "" );
				row.when = WhenText( effect );

				if( const std::string when = WhenText( step ); !when.empty() )
					row.when += ( row.when.empty() ? "" : " and " ) + when;

				row.action = step.GetString( "type" );
				row.details = DetailsText( step, true );
				row.note = step.GetString( "note" );

				if( const std::string note = effect.GetString( "note" ); !note.empty() )
					row.note = row.note.empty() ? note : note + "\n\n" + row.note;

				rows.push_back( std::move( row ) );
			}
		}
	}
}
}
