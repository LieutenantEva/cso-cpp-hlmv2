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
	int			iSequence = -1;	//The sequence it belongs to (index in the model), -1 = unknown.
	int			iIndex = -1;	//Its index in the sequence's event list (mstudioevent_t order), -1 = unknown.
};

#endif //GAME_CANIMEVENT_H