#ifndef GAME_CANIMEVENT_H
#define GAME_CANIMEVENT_H

/**
*	Data structure that contains animation event information.
*/
struct CAnimEvent final
{
	int			iEvent;
	int			iFrame;		//The event's frame in the sequence (mstudioevent_t::frame).
	const char* pszOptions;
};

#endif //GAME_CANIMEVENT_H