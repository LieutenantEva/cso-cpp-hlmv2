#ifndef GAME_EVENTS_H
#define GAME_EVENTS_H

/*
*	Events used by the game.
*/
enum Event
{
	EVENT_SPECIFIC				= 0,
	EVENT_SCRIPTED				= 1000,
	EVENT_SHARED				= 2000,
	EVENT_CLIENT				= 5000,
	
	SCRIPT_EVENT_SOUND			= 1004,		// Play named wave file (on CHAN_BODY)
	SCRIPT_EVENT_SOUND_VOICE	= 1008,		// Play named wave file (on CHAN_VOICE)
	SCRIPT_CLIENT_EVENT_SOUND	= 5004,		// Play named wave file (at a given location)

	//CSO client events that also carry a sound file (options "dir/name.wav"); found by scanning every model of the
	//game archives. The same ids sometimes carry other options (numbers, sprite specs), which are not sounds.
	CSO_CLIENT_EVENT_SOUND_5005	= 5005,
	CSO_CLIENT_EVENT_SOUND_5007	= 5007,
	CSO_CLIENT_EVENT_SOUND_5008	= 5008,
	CSO_CLIENT_EVENT_SOUND_5009	= 5009,
	CSO_CLIENT_EVENT_SOUND_5010	= 5010,
	CSO_CLIENT_EVENT_SOUND_5012	= 5012,
};

#endif //GAME_EVENTS_H