#ifndef HLMV_ENTITY_CHLMVSTUDIOMODELENTITY_H
#define HLMV_ENTITY_CHLMVSTUDIOMODELENTITY_H

#include <vector>

#include "game/entity/CStudioModelEntity.h"

namespace hlmv
{
class CHLMVState;
}

class CHLMVStudioModelEntity : public CStudioModelEntity
{
public:
	DECLARE_CLASS( CHLMVStudioModelEntity, CStudioModelEntity );

public:
	virtual void OnCreate() override;

	virtual bool Spawn() override;

	virtual void HandleAnimEvent( const CAnimEvent& event ) override;
	virtual void HandleShellSoundEvent( const CAnimEvent& event ) override { PlaySoundEvent( event ); }

	//Plays a sound event (5004, 5005, 5007...) of the weapon or of an attached model.
	void PlaySoundEvent( const CAnimEvent& event );

	/**
	*	Plays the client json's fire sounds for a muzzle event. Which samples play comes from the json alone: each sound's "when" against the "variables" (event args, random rolls, mode) for this shot.
	*/
	void PlayFireSounds( int iMuzzleEvent, const std::map<std::string, ClientValue>& values );

	/**
	*	Stops a sample the client effects started on a channel (the engine's StopSound).
	*/
	virtual void StopClientSample( const std::string& sample, int iChannel ) override;
	virtual void PlayClientSample( const std::string& sample, float flVolume, int iPitch, int iChannel ) override;

	void AnimThink();

	/**
	*	client.dll HUD_StudioEvent's first step (sub_181441A10): a client event (>= 5000) that repeats the same event
	*	number and frame within 1/30 s of an earlier one is dropped, so a model with the same event twice on a frame
	*	(v_ump45.mdl's shoot sequences) fires once. Returns true when the event is such a repeat.
	*/
	bool IsRepeatedClientEvent( const CAnimEvent& event );

	hlmv::CHLMVState* m_pState = nullptr;

private:
	struct RecentClientEvent
	{
		int iEvent;
		int iFrame;
		float flTime;
	};

	//The client keeps one list for all entities, keyed by entity index too; the viewer has one entity.
	std::vector<RecentClientEvent> m_RecentClientEvents;

	//The filter's clock: game time at the animation's speed (advanced in AnimThink by the frame step * frame rate).
	float m_flClientEventTime = 0.0f;
};

#endif //HLMV_ENTITY_CHLMVSTUDIOMODELENTITY_H