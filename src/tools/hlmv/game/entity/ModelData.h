#ifndef GAME_ENTITY_MODELDATA_H
#define GAME_ENTITY_MODELDATA_H

#include <string>
#include <vector>

#include "utility/Json.h"

/**
*	@file
*
*	The data jsons of a model (layout version 1 with "metadata"), written from the game's code:
*	data/csomv/clients/<stem>.client.json (client.dll), servers/<stem>.server.json (mp.dll), engines/<stem>.engine.json
*	(hw.dll). Each has "metadata" { version, type, note } and "models", a map keyed by game path; an entry with "basePath"
*	is a variant of that model: it uses the base's settings, a key it sets replaces the base's whole key.
*/
namespace modeldata
{
enum class Type
{
	Client,	//!< "client", clients/<stem>.client.json
	Hw,		//!< "hw", engines/<stem>.engine.json
	Mp		//!< "mp", servers/<stem>.server.json
};

const char* GetTypeName( Type type );

/** Game path with '/' separators, as written. */
std::string ToGamePath( std::string path );

/** The lower case file name of a game path or a file: what model entries are matched by. */
std::string GetPathKey( const std::string& path );

/** Reads a data json and checks its metadata; false (with a warning) if it can't be used. */
bool ReadFile( const std::string& fileName, Type type, util::JsonValue& root );

/**
*	Finds the data json of a model: next to the model (not for a model opened from the archives), then in data/csomv/.
*	@return Empty if there is none.
*/
std::string FindFile( const std::string& modelFileName, Type type );

/** The entry of a model in "models", by file name; null if there is none. */
const util::JsonValue* FindModel( const util::JsonValue& root, const std::string& modelPath );

/**
*	The settings of a model from one file: the base model's entry with the variant's keys over it.
*	@param variantPath Empty = the base model itself.
*/
util::JsonValue GetEntry( const util::JsonValue& root, const std::string& basePath, const std::string& variantPath );

/** Whether a variant's entry sets anything but its ids, texture prefix and note. */
bool HasOwnSettings( const util::JsonValue& root, const std::string& variantPath );

/** Adds the numbers of a set ("gameId") that are not in the list yet. */
void AddToSet( const util::JsonValue& entry, const std::string& key, std::vector<int>& values );

/** A json value on one line, as it is written in a file. */
std::string ToText( const util::JsonValue& value );

/** One event or effect step of a model's data, for display. */
struct Row
{
	std::string source;		//!< The file it is from: "client", "mp".
	std::string model;		//!< Game path.
	std::string trigger;	//!< When it runs: the mdl event or the sequences.
	std::string when;
	std::string action;		//!< The step's type.
	std::string details;	//!< The step's own settings.
	std::string note;
};

/** Lists the "events" and "effects" of an entry. */
void AddRows( const util::JsonValue& entry, Type type, const std::string& modelPath, std::vector<Row>& rows );
}

#endif //GAME_ENTITY_MODELDATA_H
