#ifndef GAME_SOUNDEVENTS_H
#define GAME_SOUNDEVENTS_H

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <cstring>

#include "Events.h"

/*
*	Sound file and volume of a studio event, as the game reads its options.
*	1004/1008 are the Half-Life server events; the 5xxx ids follow CSO's client.dll HUD_StudioEvent:
*	- 5004: the option is the file name as written, volume 1.
*	- 5005: the first 3 characters are always skipped (a "300"-style prefix). The game computes the volume from their raw
*	  ASCII codes ('3' + '0' * 0.1 + '0' * 0.01, about 55), which the engine clamps to 1: full volume in effect.
*	- 5012: if the first 3 characters are digits, they are skipped and the volume is d0 + d1 * 0.1 (the third digit is
*	  multiplied by 0 in the game), clamped to 1 by the engine: "040" = 0.4, "070" = 0.7, "100" and up = 1.
*	  Otherwise the whole option is the name, volume 1.
*	- 5007, 5009: name as written, volume 1. 5010: name as written, volume 0.2. (5008 is not a file: GetFootstepEventSound.)
*	Only options that end in ".wav" are sounds; the same ids carry other options too.
*/
struct CSoundEventInfo
{
	const char* pszSound = nullptr;
	float flVolume = 1.0f;
};

inline bool GetSoundEventInfo( const int iEvent, const char* const pszOptions, CSoundEventInfo& info )
{
	info = CSoundEventInfo();

	const size_t uiLength = pszOptions ? strlen( pszOptions ) : 0;

	if( uiLength <= 4 || !std::equal( pszOptions + uiLength - 4, pszOptions + uiLength, ".wav",
		[]( char c, char wav ) { return std::tolower( static_cast<unsigned char>( c ) ) == wav; } ) )
		return false;

	auto isDigit = []( char c ) { return c >= '0' && c <= '9'; };

	switch( iEvent )
	{
	case SCRIPT_EVENT_SOUND:
	case SCRIPT_EVENT_SOUND_VOICE:
	case SCRIPT_CLIENT_EVENT_SOUND:
	case CSO_CLIENT_EVENT_SOUND_5007:
	case CSO_CLIENT_EVENT_SOUND_5009:
		info.pszSound = pszOptions;
		break;

	case CSO_CLIENT_EVENT_SOUND_5010:
		info.pszSound = pszOptions;
		info.flVolume = 0.2f;
		break;

	case CSO_CLIENT_EVENT_SOUND_5005:
		//Length > 4 was checked above.
		info.pszSound = pszOptions + 3;
		break;

	case CSO_CLIENT_EVENT_SOUND_5012:
		if( isDigit( pszOptions[ 0 ] ) && isDigit( pszOptions[ 1 ] ) && isDigit( pszOptions[ 2 ] ) )
		{
			info.pszSound = pszOptions + 3;
			info.flVolume = std::min( 1.0f, ( pszOptions[ 0 ] - '0' ) + ( pszOptions[ 1 ] - '0' ) * 0.1f );
		}
		else
			info.pszSound = pszOptions;
		break;

	default:
		return false;
	}

	return *info.pszSound != '\0';
}

/*
*	5008, as client.dll HUD_StudioEvent handles it: the option is read with atoi (a file name gives 0), not played as a
*	file. Not the local player (the client adds 10000 to the number for it, which matches nothing, so no sound):
*	0 and 3: a random one of zombi/boss_footstep_1.wav and _2.wav; 1: zombi/oberon/knife_walk1.wav; 2: knife_walk2.wav;
*	4: boss_footstep_1.wav; above 4: none. The client also shakes the screen for a close listener (not shown here).
*	iRandom is any random number, its lowest bit picks the footstep.
*/
inline const char* GetFootstepEventSound( const char* const pszOptions, const int iRandom )
{
	switch( pszOptions ? std::atoi( pszOptions ) : 0 )
	{
	case 0:
	case 3:
		return ( iRandom & 1 ) ? "zombi/boss_footstep_1.wav" : "zombi/boss_footstep_2.wav";
	case 1: return "zombi/oberon/knife_walk1.wav";
	case 2: return "zombi/oberon/knife_walk2.wav";
	case 4: return "zombi/boss_footstep_1.wav";
	default: return nullptr;
	}
}

#endif //GAME_SOUNDEVENTS_H
