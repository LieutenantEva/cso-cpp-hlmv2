#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <cstring>
#include <string>

#include "game/EffectEvents.h"
#include "game/SoundEvents.h"

#include "soundsystem/SoundConstants.h"
#include "soundsystem/ISoundSystem.h"

#include "cvar/CCVar.h"

#include "shared/CWorldTime.h"
#include "shared/Logging.h"

#include "../CHLMVState.h"

#include "CHLMVStudioModelEntity.h"

//TODO: remove
extern soundsystem::ISoundSystem* g_pSoundSystem;

static cvar::CCVar s_ent_playsounds( "s_ent_playsounds", cvar::CCVarArgsBuilder().FloatValue( 0 ).HelpInfo( "Whether or not to play sounds triggered by animation events" ) );
static cvar::CCVar s_ent_pitchframerate( "s_ent_pitchframerate", cvar::CCVarArgsBuilder().FloatValue( 0 ).HelpInfo( "If non-zero, event sounds are pitch modulated based on the framerate" ) );

//client.dll byte_182FAF0BE[672 * entindex], set by the server (its readers pick the ZB5 zombie or human gauge art): HUD_StudioEvent draws no muzzle flash while it is set.
static cvar::CCVar cl_zombie( "cl_zombie", cvar::CCVarArgsBuilder().FloatValue( 0 ).HelpInfo( "If non-zero, the weapon's owner has the client's per-entity zombie flag set: no muzzle flash is drawn" ) );

LINK_ENTITY_TO_CLASS( studiomodel, CHLMVStudioModelEntity );

void CHLMVStudioModelEntity::OnCreate()
{
	BaseClass::OnCreate();

	SetThink( &ThisClass::AnimThink );

	//Always think for smooth animations
	SetFlags( entity::FL_ALWAYSTHINK );
}

bool CHLMVStudioModelEntity::Spawn()
{
	SetSequence( 0 );
	SetController( 0, 0.0f );
	SetController( 1, 0.0f );
	SetController( 2, 0.0f );
	SetController( 3, 0.0f );
	SetMouth( 0.0f );

	const studiohdr_t* pStudioHdr = GetModel()->GetStudioHeader();

	for( int n = 0; n < pStudioHdr->numbodyparts; ++n )
		SetBodygroup( n, 0 );

	SetSkin( 0 );


	return true;
}

bool CHLMVStudioModelEntity::IsRepeatedClientEvent( const CAnimEvent& event )
{
	//sub_181441A10( entindex, event, frame ): server events pass untouched.
	if( event.iEvent < EVENT_CLIENT )
		return false;

	//The client compares against its own time (cl.time), in which the weapon animates at 1x. The viewer's animation
	//speed (Sequences tab) plays faster or slower than that, so this uses the animation's clock: 1/30 s of game time.
	const float flNow = m_flClientEventTime;

	//Walk the list from the oldest entry: an entry older than 1/30 s is removed, a live entry with the same event
	//and frame drops this one (its time is not refreshed); past the end the event is added and passes.
	for( auto it = m_RecentClientEvents.begin(); it != m_RecentClientEvents.end(); )
	{
		if( flNow > it->flTime + 0.033333335f )
		{
			it = m_RecentClientEvents.erase( it );
			continue;
		}

		if( it->iEvent == event.iEvent && it->iFrame == event.iFrame )
			return true;

		++it;
	}

	m_RecentClientEvents.push_back( { event.iEvent, event.iFrame, flNow } );

	return false;
}

void CHLMVStudioModelEntity::HandleAnimEvent( const CAnimEvent& event )
{
	//client.dll HUD_StudioEvent drops repeated client events before doing anything else.
	if( IsRepeatedClientEvent( event ) )
		return;

	//client.dll HUD_StudioEvent: an option starting with '#' goes to the engine's R_MuzzleFlash2 instead of the
	//numeric muzzle flash (and without the zombie check), e.g. v_ignitebomb.mdl's fuse sparks.
	const bool bEffectEvent = IsEffectEvent( event.iEvent, event.pszOptions );

	if( bEffectEvent )
		TriggerEffectEvent( event.iEvent, event.pszOptions );

	//The flash comes from the mdl option; the client adds 10000 for the view entity (Weapon Origin view here). The game's
	//fire event plays the sound and ejects the shell; the viewer takes the muzzle events for it.
	if( IsMuzzleEvent( event.iEvent ) )
		HandleMuzzleEvent( event, !bEffectEvent && !cl_zombie.GetBool(), m_pState->UsingWeaponOrigin(), m_pState->GetRightHand() );

	//TODO: move to subclass.
	switch( event.iEvent )
	{
	case SCRIPT_EVENT_SOUND:
	case SCRIPT_EVENT_SOUND_VOICE:
	case SCRIPT_CLIENT_EVENT_SOUND:
	case CSO_CLIENT_EVENT_SOUND_5005:
	case CSO_CLIENT_EVENT_SOUND_5007:
	case CSO_CLIENT_EVENT_SOUND_5009:
	case CSO_CLIENT_EVENT_SOUND_5010:
	case CSO_CLIENT_EVENT_SOUND_5012:
	case CSO_CLIENT_EVENT_SOUND_5008:
		PlaySoundEvent( event );
		break;

	case CSO_CLIENT_EVENT_SPARKS:
		TriggerSparkEvent( event.iEvent, event.pszOptions );
		break;

	case CSO_CLIENT_EVENT_HUD_STATE:
		//client.dll only stores atoi( option ) in a global when the entity is the local player: no effect to show.
		break;

	case CSO_CLIENT_EVENT_SENTENCE:
		//client.dll sub_1814D49B0: "%!name" is looked up in the game's sentence table and played, which needs
		//the sentence data the viewer does not have (the same sentence names exist in no sample archive).
		Message( "Event 5050 sentence \"%s\" not played: no sentence table\n", event.pszOptions );
		break;

	default: break;
	}
}

void CHLMVStudioModelEntity::PlaySoundEvent( const CAnimEvent& event )
{
	switch( event.iEvent )
	{
	case SCRIPT_EVENT_SOUND:			// Play a named wave file
	case SCRIPT_EVENT_SOUND_VOICE:
	case SCRIPT_CLIENT_EVENT_SOUND:
	case CSO_CLIENT_EVENT_SOUND_5005:
	case CSO_CLIENT_EVENT_SOUND_5007:
	case CSO_CLIENT_EVENT_SOUND_5009:
	case CSO_CLIENT_EVENT_SOUND_5010:
	case CSO_CLIENT_EVENT_SOUND_5012:
		{
			//Only options that name a sound file; events of these ids without a file path are ignored.
			//CSO's 5005/5012 options put a volume before the path ("070weapons\x.wav"), read as the game does.
			CSoundEventInfo info;

			if( !GetSoundEventInfo( event.iEvent, event.pszOptions, info ) )
				break;

			if( s_ent_playsounds.GetBool() )
			{
				int iPitch = soundsystem::PITCH_NORM;
				
				if( s_ent_pitchframerate.GetBool() )
				{
					iPitch = static_cast<int>( iPitch * GetFrameRate() );
				}

				//The channel each event plays on: client.dll HUD_StudioEvent (sub_181443390) plays 5004 / 5005 through
				//PlaySoundByNameAtLocation (CHAN_AUTO), 5007 on CHAN_WEAPON, 5009 / 5010 / 5012 on CHAN_AUTO; the server
				//events play on CHAN_BODY (1004) and CHAN_VOICE (1008), as the SDK's CBaseMonster::HandleAnimEvent does.
				int iChannel = soundsystem::CHAN_AUTO;

				if( event.iEvent == SCRIPT_EVENT_SOUND )
					iChannel = soundsystem::CHAN_BODY;
				else if( event.iEvent == SCRIPT_EVENT_SOUND_VOICE )
					iChannel = soundsystem::CHAN_VOICE;
				else if( event.iEvent == CSO_CLIENT_EVENT_SOUND_5007 )
					iChannel = soundsystem::CHAN_WEAPON;

				g_pSoundSystem->PlaySound( info.pszSound, info.flVolume * soundsystem::VOLUME_NORM, iPitch, iChannel );
			}

			break;
		}

	case CSO_CLIENT_EVENT_SOUND_5008:
		{
			//A footstep picked by the option's number (the viewer entity is never the local player).
			const char* const pszSound = GetFootstepEventSound( event.pszOptions, std::rand() );

			if( pszSound && s_ent_playsounds.GetBool() && g_pSoundSystem )
				g_pSoundSystem->PlaySound( pszSound, soundsystem::VOLUME_NORM, soundsystem::PITCH_NORM, soundsystem::CHAN_AUTO );

			break;
		}

	default: break;
	}
}

void CHLMVStudioModelEntity::StopClientSample( const std::string& sample, const int iChannel )
{
	if( g_pSoundSystem )
		g_pSoundSystem->StopSound( sample.c_str(), iChannel );
}

void CHLMVStudioModelEntity::PlayClientSample( const std::string& sample, const float flVolume, const int iPitch, const int iChannel )
{
	if( s_ent_playsounds.GetBool() && g_pSoundSystem )
		g_pSoundSystem->PlaySound( sample.c_str(), flVolume * soundsystem::VOLUME_NORM, iPitch, iChannel );
}

float CHLMVStudioModelEntity::GetClientSampleDuration( const std::string& sample )
{
	return g_pSoundSystem ? g_pSoundSystem->GetSoundDuration( sample.c_str() ) : 0.0f;
}

void CHLMVStudioModelEntity::AnimThink()
{
	//The weapon's client think: effects for a new view model sequence (stickybomb sprites...).
	UpdateSequenceEffects( m_pState->GetRightHand() );

	//The attached view models animate as entities of their own: their muzzle and sound events.
	DispatchShellEvents();

	//The view model parts too: their events, sounds, flashes and json effects.
	DispatchPartEvents( m_pState->GetRightHand() );

	//Delayed shots, and the shots of sequences without muzzle events.
	UpdateShots( !cl_zombie.GetBool(), m_pState->UsingWeaponOrigin(), m_pState->GetRightHand() );

	if( !m_pState->playSequence )
		return;

	//The weapon's idle sound and other repeated sounds.
	UpdateLoopSounds( static_cast<float>( WorldTime.GetCurrentTime() ) );

	const float flTime = AdvanceFrame( 0.0f, 0.1f );

	//Game time as the animation sees it: the frame's time step scaled by the animation speed (1 = the game's).
	m_flClientEventTime += flTime * GetFrameRate();

	DispatchAnimEvents( true );
}