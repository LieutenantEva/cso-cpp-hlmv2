#ifndef GAME_CSTUDIOMODELENTITY_H
#define GAME_CSTUDIOMODELENTITY_H

#include <algorithm>
#include <array>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include "shared/studiomodel/CStudioModel.h"
#include "shared/renderer/studiomodel/CModelRenderInfo.h"

#include "game/CAnimEvent.h"
#include "game/Events.h"

#include "CBaseAnimating.h"
#include "CSOGameTables.h"
#include "ModelData.h"

enum class StudioLoopingMode
{
	AlwaysLoop = 0,
	NeverLoop,
	UseSequenceSetting
};

/**
*	Studio model entity.
*/
class CStudioModelEntity : public CBaseAnimating
{
public:
	DECLARE_CLASS( CStudioModelEntity, CBaseAnimating );

public:
	typedef std::vector<const mstudiomesh_t*> MeshList_t;

public:
	virtual void OnDestroy() override;

	virtual bool Spawn() override;

	virtual void Draw( renderer::DrawFlags_t flags ) override;

	/**
	*	Advances the frame. If dt is 0, advances to current time, otherwise, advances by the given amount of time.
	*	TODO: clamp dt to positive?
	*	@param dt Delta time.
	*	@param flMax Maximum amount of time to advance by. If -1, no limit.
	*	@return Delta time that was used to advance the frame. Can be 0.
	*/
	float	AdvanceFrame( float dt = 0.0f, const float flMax = -1.f );

	/**
	*	Gets an animation event for the current sequence for the given time range.
	*	@param event Output. Event data.
	*	@param flStart Start of the range of frames to check.
	*	@param flEnd End of the range of frames to check.
	*	@param index Event index to start checking at.
	*	@param bAllowClientEvents Whether to process client events or not.
	*	@return Next event index to use as the index parameter. If 0, no more events are left.
	*/
	int		GetAnimationEvent( CAnimEvent& event, float flStart, float flEnd, int index, const bool bAllowClientEvents );

	/**
	*	Dispatches events for the current sequence and frame. This will dispatch events between the frame number during last call to DispatchAnimEvents and the current frame.
	*	@param bAllowClientEvents Whether to process client events or not.
	*/
	void	DispatchAnimEvents( const bool bAllowClientEvents );

	/**
	*	Method to handle animation events. Override to handle events.
	*/
	virtual void HandleAnimEvent( const CAnimEvent& event );

public:
	/**
	*	Sets the frame for this model.
	*	@param iFrame Frame to use.
	*	@return Frame that is currently used.
	*/
	int SetFrame( const int iFrame );

	/**
	*	Starts the current sequence over like the game sending the animation again: frame 0, the view model parts and
	*	the sequence's effects (attached models, sprites) restart.
	*/
	void RestartSequence();

	/**
	*	Stops the repeated sounds: they do not play again until a step starts them.
	*/
	void StopLoopSounds() { m_Loops.clear(); }

private:
	studiomdl::CStudioModel* m_pModel = nullptr;

	int		m_iSequence			= 0;				// sequence index
	int		m_iBodygroup		= 0;				// bodypart selection	
	int		m_iSkin				= 0;				// skin group selection
	byte	m_uiController[ STUDIO_MAX_CONTROLLERS ] = { 0, 0, 0, 0 };	// bone controllers
	byte	m_uiMouth			= 0;				// mouth position
	byte	m_uiBlending[ STUDIO_MAX_BLENDERS ]	= { 0, 0 };			// animation blending

	float	m_flLastEventCheck	= 0;				//Last time we checked for animation events.
	float	m_flAnimTime		= 0;				//Time when the frame was set.

	StudioLoopingMode m_LoopingMode = StudioLoopingMode::AlwaysLoop;
	studiomdl::StudioAnimScaleMode m_AnimScaleMode = studiomdl::StudioAnimScaleMode::Default;

public:
	/**
	*	One texture of a weapon paint: the model texture index and the image that replaces it
	*	(resource/WeaponPaint/WeaponPaint_Texture.csv: model file name, texture index, paint item id, file).
	*/
	struct WeaponPaintTexture
	{
		int iIndex = -1;
		std::string file;		//!< Game path, e.g. "resource/WeaponPaint/texture/ak47_redlight_v.bmp".
		std::string resolved;	//!< File found when the paint was applied, empty if not found.
	};

	struct WeaponPaint
	{
		int iId = 0;			//!< Paint item id (Item.csv), the entity's paint field (+796) in game.
		std::string name;		//!< Item.csv name, e.g. "WeaponPaint1".
		std::string title;		//!< Display name from the game's localization (UTF-8), may be empty.
		std::vector<WeaponPaintTexture> textures;
	};

	/**
	*	Texture overrides of a view model part and the textures they own (freed with it).
	*/
	struct PartTextureOverrides
	{
		std::vector<studiomdl::TextureOverride> overrides;	//!< By raw texture index of the part, empty if none.
		std::vector<GLuint> textures;
		std::vector<GLuint> cubeTextures;

		PartTextureOverrides() = default;
		PartTextureOverrides( PartTextureOverrides&& other ) noexcept { *this = std::move( other ); }
		PartTextureOverrides& operator=( PartTextureOverrides&& other ) noexcept;
		PartTextureOverrides( const PartTextureOverrides& ) = delete;
		PartTextureOverrides& operator=( const PartTextureOverrides& ) = delete;
		~PartTextureOverrides() { Free(); }

		void Free();
	};

	/**
	*	One game state of a view model part: what the client code puts in the part record
	*	(sequence +4, body +8, skin +12, start frame +16, frame rate +20).
	*/
	struct ViewModelPartState
	{
		std::string name;
		std::string note;
		int iSequence = 0;			//!< -1: the main model's sequence and frame.
		int iBodygroup = 0;			//!< -1: the main model's body.
		int iSkin = 0;				//!< -1: the main model's skin (sfboomerang parts copy it).
		float flFrame = 0;			//!< Start frame.
		float flFrameRate = 1.0f;	//!< 0 holds flFrame (alteration ammogun gauge).
	};

	struct ClientEffectStep;

	/**
	*	An ejected shell: a studio model tempent (R_TempModel: FTENT_GRAVITY | FTENT_COLLIDEWORLD, + FTENT_ROTATE for a
	*	sound type). Simulated in the view model's space after its scale (mirrored by cl_righthand), placed at the first draw.
	*/
	struct ShellTempEnt
	{
		studiomdl::CStudioModel* pModel = nullptr;
		int iAttachment = 0;
		bool bPlaced = false;
		glm::vec3 vecOrigin{ 0 };
		glm::vec3 vecVelocity{ 0 };
		glm::vec3 vecAngles{ 0 };		//!< Pitch, yaw, roll in degrees.
		glm::vec3 vecAVelocity{ 0 };
		bool bRotate = false;
		int iBody = 0;
		int iSequence = 0;
		int iSkin = 0;					//!< -1: the main model's skin.
		bool bView = false;				//!< A view effect: stays at the view origin, no gravity, plays its sequence.
		const ClientEffectStep* pStep = nullptr;	//!< View effect: the step that attached it; its "when" (or its states') shows and hides it.
		int iState = -1;				//!< Standalone model: the state it is in, -1 = none (hidden).
		bool bHidden = false;
		bool bFollowMain = false;		//!< Plays the main model's sequence and frame.
		float flStartFrame = 0;
		float flStart = 0;
		float flFrameRate = 1;
		float flDie = 0;
		float flLastFrame = -1;			//!< View effect: the frame its animation events were last dispatched for, -1 = none yet.
		studiomdl::MuzzleFlash muzzleFlash;	//!< View effect: the flash of its own muzzle events, at its own attachment.
		bool bMuzzleFlash = false;
		bool bMuzzleFlashDrawn = false;
		float flMuzzleFlashEnd = 0;
		bool bFlashAnimate = false;		//!< The flash is an effect event (#I...): its sprite animates by itself for flFlashLife seconds.
		bool bFlashLoop = false;
		float flFlashStart = 0;
		float flFlashRate = 0;
		float flFlashLife = 0;
	};

	/**
	*	A model drawn together with this one, like the game's view model parts (ISharedDataMgr::ViewModelParts slots,
	*	or the view entity's own parts fields, e.g. models/v_roboarm_parts.mdl). The game picks them in client code per
	*	weapon, so the viewer reads them from the model's "viewModelParts" in its client data.
	*/
	struct ViewModelPart
	{
		std::unique_ptr<studiomdl::CStudioModel> pModel;
		std::string modelName;		//!< As written in the json ("models/v_x_parts.mdl").
		std::string note;
		int iSlot = 0;				//!< The game's slot (0 or 1); informational.
		bool bEnabled = true;

		ViewModelPartState current;					//!< What is drawn.
		std::vector<ViewModelPartState> states;		//!< Named game states from the json, may be empty.
		int iState = -1;							//!< Index in states, -1 = custom.

		float flStartTime = 0;		//!< Anim start time (record +24), on m_flViewEffectClock: set when the state or sequence changes.

		//The part's own <model file stem>.weaponpaint.json, used with the main model's paint id: the part is drawn
		//with the view entity (its paint field, +796) and the paint table is keyed by the drawn model's file name.
		std::vector<WeaponPaint> paints;
		std::string paintFile;
		PartTextureOverrides textureOverrides;

		//Run time: the part is an animated model of its own, with its own events and effects. Its muzzle flash and effect
		//events live in 'flash' (the shell struct holds the same fields), the sprites of its json in 'tempEnts'.
		ShellTempEnt flash;
		std::vector<studiomdl::SpriteTempEnt> tempEnts;
		float flTempEntTime = -1;
		int iEventSequence = -1;		//!< Sequence the events were last dispatched for, -1 = none (starts over).
		float flEventFrame = -1;		//!< Frame they were dispatched up to.
	};

	/**
	*	UV scroll speed of one bodypart of the view model (the client's ISharedDataMgr bodypart table).
	*/
	struct BodyPartScroll
	{
		studiomdl::BodyPartUVScroll speed;	//!< 1/255 texture per second.
		std::string note;
	};

	/**
	*	A number or a string from the client json ("variables" values, "when" operands).
	*/
	struct ClientValue
	{
		bool bString = false;
		double flNumber = 0;
		std::string string;

		bool operator==( const ClientValue& other ) const
		{
			return bString == other.bString && ( bString ? string == other.string : flNumber == other.flNumber );
		}

		std::string ToString() const;
	};

	/**
	*	A sequence given in the client json: an integer is the sequence's index in the model (sequence names can repeat),
	*	a string a label pattern ('*' matches any text, case ignored).
	*/
	struct SequenceSpec
	{
		std::string pattern;
		int iIndex = -1;		//!< >= 0: matches that sequence only.

		std::string ToString() const { return iIndex >= 0 ? std::to_string( iIndex ) : pattern; }
	};

	static SequenceSpec ParseSequenceSpec( const util::JsonValue& value );
	static bool SequenceMatches( const SequenceSpec& spec, int iSequence, const char* pszLabel );
	static bool MatchesAny( const std::vector<SequenceSpec>& specs, int iSequence, const char* pszLabel );

	/** The label of a sequence of the model, empty if there is none. */
	const char* GetSequenceLabel( int iSequence ) const;

	/**
	*	One input of the fire handlers and effects ("variables" of a model's data), e.g. an event_args_t field, a random roll or
	*	the weapon's mode. Its value: the one picked in the Weapon State tab, else the first "setBySequences" rule for the current
	*	sequence, else the default. It belongs to the model that declares it: that model's "when" tests look there first, then
	*	in the main model's. The built-in "gameId" is the weapon picked in the Weapon State tab.
	*/
	struct ClientVariable
	{
		std::string name;
		std::string model;		//!< Game path of the attached model or part that declares it, empty = the main model.
		std::string note;

		struct Choice
		{
			ClientValue value;
			bool bRandom = false;		//!< RandomLong( iRandomMin, iRandomMax ), rolled once per shot, instead of value.
			int iRandomMin = 0;
			int iRandomMax = 0;
			std::string name;

			std::string ToString() const;
		};

		std::vector<Choice> values;		//!< Never empty.
		size_t uiDefault = 0;			//!< Index into values.

		struct SequenceRule
		{
			std::vector<SequenceSpec> sequences;
			ClientValue value;
		};

		std::vector<SequenceRule> bySequence;

		int iPicked = -1;				//!< Index into values picked in the UI, -1 = automatic.
	};

	/**
	*	One test of a sound's "when": the variable's value (taken modulo iMod when not 0) compared with value.
	*/
	struct ClientCondition
	{
		std::string variable;
		std::string op = "==";			//!< ==, !=, <, <=, >, >=.
		int iMod = 0;
		ClientValue value;
	};

	/**
	*	What the "events" of a model's data have in common: they run at a shot when all their "when" conditions hold.
	*/
	struct ClientEvent
	{
		std::string eventName;		//!< "name": the client's fire event name ("usp", "deagled_left").
		std::vector<ClientCondition> conditions;	//!< "when", empty = always.
		int iMuzzleEvent = -1;		//!< "id": only at this mdl event (dual weapons: one per gun), -1 = at any shot.
		float flDelay = 0;			//!< Seconds after the shot.
	};

	/**
	*	A fire sound the client plays for the weapon.
	*/
	struct ClientSound : ClientEvent
	{
		std::vector<std::string> samples;	//!< "path", relative to the sound directory; one of these at random.
		int iChannel = 0;			//!< Engine channel (CHAN_*).
		float flVolume = 1.0f;
		int iPitchMin = 100;
		int iPitchMax = 100;
		std::string pitchAddFrom;	//!< Pitch = iPitchMin + this variable's value instead of a random pitch.
	};

	/**
	*	A shell the client's fire handler ejects for the local player: EV_GetDefaultShellInfo (client.dll sub_1814460F0) gives
	*	the velocity, the handler replaces the origin with a view model attachment and may scale the velocity, EV_EjectBrass
	*	(sub_181445FB0) makes the tempent through efx R_TempModel (hw.dll sub_18090DD10) and HUD_TempEntUpdate (client.dll)
	*	moves it.
	*/
	struct ClientShell : ClientEvent
	{
		std::vector<std::string> models;	//!< "path": "models/pshell.mdl"; one of these at random.
		int iAttachment = 1;			//!< View model attachment the shell starts at.
		bool bShotgun = false;			//!< "mode" 1: R_TempModel sound type 2 (shotgun shell) instead of 1.
		float flSpinScale = 1;			//!< EV_EjectBrass multiplies the random angular velocity by this.
		float flSide[ 2 ] = { 1, -1 };	//!< Sign of the sideways speed along the view's right: cl_righthand 0, other values.
		int iRoll[ 2 ] = { 0, 0 };		//!< Quarter turn of the view's right / up axes before the velocity: 0 none,
										//!< 1 right = -up and up = right, -1 right = up and up = -right; cl_righthand 0, other values.
		float flVelocityScale = 1;		//!< The handler's velocity scale (all axes)...
		float flUpAdd = 0;				//!< ...and what it adds to the vertical speed after.
	};

	/**
	*	Gun smoke the client's fire handler makes: each puff is one call of client.dll sub_180ED95A0 (CS 1.6
	*	EV_HLDM_CreateSmoke) from a view model attachment along the view's forward. The handlers make it only while the client
	*	command "gunsmoke" has toggled it on (byte_182D1E8F8, off at start); "obeyCvar": false is a call without that test.
	*/
	struct ClientSmokePuff
	{
		int iType = 3;					//!< "mode": 0/1 black_smoke1-4 (grows, fades), 2 wall_puff1-4, 3 pistol_smoke1-2, 4 rifle_smoke1-3.
		int iSpeed = 0;					//!< "forwardSpeed"; the game adds RandomLong(0,5) when not 0.
		float flScale = 1;				//!< The sprite scale is this + RandomFloat(0, this / 2).
		glm::vec3 vecColor{ 255.0f };	//!< Render color 0-255.
		float flFrameRate = 10;			//!< Sprite frames per second; it lives one pass of its frames.
		bool bWind = false;				//!< Drifts with the shared wind (sub_180EE1770) as it rises.
		float flForwardVelocity = 0;	//!< The base velocity the handler passes = forward * this (+ the player's).
	};

	struct ClientSmoke : ClientEvent
	{
		int iAttachment = 0;			//!< View model attachment the puffs start at.
		bool bObeyCvar = true;			//!< Only while the viewer's gunsmoke cvar is on.
		float flForward = 0;			//!< The puffs start this far along the view's forward from the attachment.
		bool bRandomScale = false;		//!< "randomSizeScale": [ min, max ] drawn once per shot and added to each puff's scale.
		float flRandomScale[ 2 ] = { 0, 0 };
		std::vector<ClientSmokePuff> puffs;
	};

	/**
	*	A "weaponFire" event. With neither "id" nor "overrideEventIndex" it adds a shot each time its sequence starts (over), for
	*	models whose fire sequences have no muzzle event (v_mg36xmas, v_chainsawex); else it changes the mdl's muzzle events it
	*	matches. The first entry that matches wins (a failed "when" is no match).
	*/
	struct ClientWeaponFire
	{
		enum class Mode
		{
			Normal = 0,		//!< Muzzle flash and shot (sounds, shells, smoke).
			MuzzleOnly = 1,	//!< An extra flash of a shot, not a shot.
			NoMuzzle = 2,
			Empty = 3		//!< The dry-fire sound (an empty clip).
		};

		std::vector<ClientCondition> conditions;
		float flDelay = 0;
		Mode mode = Mode::Normal;
		std::vector<SequenceSpec> sequences;
		bool bChangesEvent = false;
		int iMuzzleEvent = -1;		//!< "id" of the mdl events it changes, -1 = every muzzle event.
		int iEventIndex = -1;		//!< "overrideEventIndex": the event at this position in the sequence's list instead.
		int iMuzzleOptionAdd = 0;	//!< What client.dll HUD_StudioEvent adds to the mdl's muzzle option for the weapon id (e.g. 200004).
	};

	/**
	*	Applies data/csomv/engines/<sprite file name>.engine.json to a sprite just loaded: what hw.dll's sprite loader
	*	changes for that name ("origin"). None found: the sprite stays as its file says.
	*	@param name Game path of the sprite, e.g. "sprites/flame3.spr": its key in the json's "sprites".
	*/
	static void ApplySpriteEngineData( const std::string& name, sprite::msprite_t* pSprite );

	/**
	*	One step of an "effects" entry: what a weapon's code does when the view model's sequence changes.
	*/
	struct ClientEffectStep
	{
		enum class Type
		{
			AttachSprite,	//!< ISharedDataMgr +1680 command 0: sprites following attachments (hw.dll sub_180910070, type 2).
			AttachModel,	//!< +1680 command 0, type 1: a model at the view origin playing a sequence (sub_180910070 case 1).
			AttachStandalone,	//!< A model at the view origin that runs by itself: the first state whose "when" holds (the mgsm launcher).
			RemoveSprites,	//!< +1680 command 2 (attach effects without flag 0x10) or 1 (all).
			Sound,			//!< One sound, picked at random from samples (e.g. the server's shotgun insert sound, mp.dll sub_181958D60).
			LoopSound,		//!< A sound repeated on a timer: the weapon's idle sound (client.dll sub_180F55D10 + vfuncs +1192 / +1176)...
			StopSound,		//!< Stops samples on a channel (all of them without samples) and their timers.
			Spawner			//!< The weapon's think respawning sprites on a timer (CBuffM249, sub_18087B430) until the sequence changes.
		};

		struct SpawnSprite
		{
			std::vector<int> attachments;		//!< One of these at random each time.
			std::vector<int> endAttachments;	//!< The attachment the sprite travels to over its life, empty = it stays.
			float flScale = 1;
		};

		/** A state of a standalone model. */
		struct ModelState
		{
			std::string name;
			std::vector<ClientCondition> conditions;
			SequenceSpec sequence;
			bool bFollowSequence = false;	//!< "sequence" -1: the main model's sequence and frame.
			int iSkin = 0;					//!< -1: the main model's.
			int iBody = 0;					//!< -1: the main model's.
			float flStartFrame = 0;
			float flFrameRate = 1;
		};

		Type type = Type::Sound;
		std::vector<ClientCondition> conditions;	//!< "when": the step runs only if all hold; an attached model shows only while they do.
		float flDelay = 0;				//!< Seconds after the sequence starts (cancelled if the sequence changes first).

		std::string path;				//!< The sprite or model attached.
		std::string leftHandPath;		//!< Used instead when cl_righthand is 0.
		int iAttachment = 0;			//!< Flag 1: this attachment; else attachments 0 to iAttachment - 1.
		float flScale = 1;
		float flFrameRate = 10;
		int iFlags = 0;					//!< The game's flags (1 one attachment, 4 keep others, 0x10 persistent, 0x20 once, 0x40 random frame, 0x80 alpha).
		float flLife = -1;				//!< Seconds, less than 0 = until removed.
		SequenceSpec modelSequence;		//!< AttachModel: a label or an index...
		int iSequenceMin = -1;			//!< ...or RandomLong( min, max ) when not -1.
		int iSequenceMax = -1;
		bool bSkipIfLast = false;		//!< Not added when it is the sprite the last such step added (the weapon remembers it until deployed).
		std::vector<ModelState> states;	//!< AttachStandalone.

		bool bRemoveAll = false;

		std::vector<std::string> samples;	//!< Sound: one of these at random; LoopSound: the one sample; StopSound: the samples to stop.
		int iChannel = 0;				//!< Engine channel (CHAN_*).
		float flVolume = 1;
		int iPitchMin = 100;
		int iPitchMax = 100;
		float flInterval = 0;			//!< LoopSound: seconds between plays, <= 0 = the sample's duration at the pitch played.
		bool bNoCutting = false;		//!< LoopSound: a loop of the same sample and channel that runs is kept instead of restarted.

		//Spawner: every flInterval seconds the next set of sprites is made (the sets alternate), each on its attachment with
		//one of spawnSprites at random, flFrameRate fps, living flLife seconds. Each grows by RandomFloat( flGrowMin, flGrowMax )
		//scale units per second and fades out over the last half of its life (hw.dll sub_180910070 type 3, think sub_1809108E0).
		std::vector<std::vector<SpawnSprite>> spawnSets;
		std::vector<std::string> spawnSprites;
		float flGrowMin = 0;
		float flGrowMax = 0;
	};

	struct ClientSequenceEffect
	{
		std::vector<SequenceSpec> sequences;	//!< Sequences by index or label pattern.
		std::vector<ClientEffectStep> steps;
		bool bEachLoop = false;		//!< Runs again each time the sequence starts over (the game sends the animation again).
		std::vector<ClientCondition> conditions;	//!< "when": the entry runs only if all hold when its sequence starts.
	};

private:
	std::vector<ViewModelPart> m_ViewModelParts;

	std::vector<ClientSound> m_ClientSounds;
	std::vector<ClientVariable> m_ClientVariables;

	std::vector<ClientWeaponFire> m_ClientWeaponFires;
	int m_iShotSequence = -1;	//!< Sequence UpdateShots last saw.
	float m_flShotFrame = 0;

	/** A shot of the weapon: what an mdl muzzle event, or a "weaponFire" entry that adds one, does. */
	struct Shot
	{
		float flDue = 0;
		ClientWeaponFire::Mode mode = ClientWeaponFire::Mode::Normal;
		int iEvent = 5001;
		int iFlashEvent = 0;		//!< 0 = no muzzle flash.
		std::string flashOptions;
		int iMuzzleOptionAdd = 0;
		bool bViewModel = false;
		int iRightHand = 1;
		std::map<std::string, ClientValue> values;	//!< The variables' values of this shot, shared by everything it does.
	};

	/** An event of a shot that waits for its "delay". */
	struct PendingShotEvent
	{
		float flDue = 0;
		const ClientSound* pSound = nullptr;
		const ClientShell* pShell = nullptr;
		const ClientSmoke* pSmoke = nullptr;
		int iRightHand = 1;
		std::map<std::string, ClientValue> values;
	};

	std::vector<Shot> m_PendingShots;
	std::vector<PendingShotEvent> m_PendingShotEvents;

	void FireShot( const Shot& shot );
	void PlayFireSound( const ClientSound& sound, const std::map<std::string, ClientValue>& values );
	void EjectShell( const ClientShell& shell, int iRightHand );
	void MakeSmoke( const ClientSmoke& smoke );

	std::vector<ClientShell> m_ClientShells;
	std::vector<ClientSmoke> m_ClientSmokes;
	std::vector<ClientSequenceEffect> m_SequenceEffects;

	/**
	*	A "tint" of "bodypartEffects": while its "when" holds, the strength of the bodypart's tint goes to flTarget by flSpeed per
	*	second (0 = no change, less than 0 = at once); it stays when no entry holds. The colour is lerp(white, color, strength).
	*/
	struct ClientBodyPartTint
	{
		int iBodyPart = 0;
		studiomdl::BodyPartTint color;
		float flTarget = 0;
		float flSpeed = 1;
		std::vector<ClientCondition> conditions;
	};

	/** A "uvScroll" of "bodypartEffects" with a "when": it scrolls the bodypart while that holds. */
	struct ClientBodyPartScroll
	{
		int iBodyPart = 0;
		studiomdl::BodyPartUVScroll speed;
		std::vector<ClientCondition> conditions;
	};

	std::vector<ClientBodyPartTint> m_ClientBodyPartTints;
	std::vector<ClientBodyPartScroll> m_ClientBodyPartScrolls;
	std::array<float, studiomdl::MAX_UVSCROLL_BODYPARTS> m_flBodyPartTintAmount{};	//!< Current strength of each bodypart's tint...
	std::array<studiomdl::BodyPartTint, studiomdl::MAX_UVSCROLL_BODYPARTS> m_BodyPartTintColor{};	//!< ...and its full colour.
	float m_flBodyPartTintTime = -1;
	std::array<studiomdl::BodyPartTint, studiomdl::MAX_UVSCROLL_BODYPARTS> m_BodyPartTintNow{};
	std::array<studiomdl::BodyPartUVScroll, studiomdl::MAX_UVSCROLL_BODYPARTS> m_BodyPartUVScrollNow{};

	//The wind of the smoke callback sub_180EE1770 (client.dll globals: speed dword_1829C22BC / 22C0, direction
	//dword_18239679C / 686C), shared by all puffs.
	float m_flSmokeWind[ 2 ] = { 0, 0 };
	int m_iSmokeWindDir[ 2 ] = { 0, 0 };
	void SmokeThink( studiomdl::SpriteTempEnt& tempEnt, float flFrameTime );


	std::vector<ShellTempEnt> m_Shells;
	float m_flViewEffectClock = 0;	//!< Seconds the weapon's animation has played (speed applied); the attached view models' clock.
	float m_flShellTime = -1;
	std::map<std::string, std::unique_ptr<studiomdl::CStudioModel>> m_ShellModels;	//!< By json name, null if not found.

	static constexpr int MAX_ATTACHMENT_ORIGINS = 32;
	std::array<glm::vec3, MAX_ATTACHMENT_ORIGINS> m_AttachmentOrigins{};
	int m_iNumAttachmentOrigins = 0;

	std::map<std::string, sprite::msprite_t*> m_EffectSprites;	//!< Attach effect sprites by name, null if not found.
	int m_iEffectSequence = -1;		//!< Sequence the effects last ran for, -1 = none (the helper's +24).
	float m_flEffectFrame = 0;		//!< Frame seen by the last effects update, to tell when the sequence starts over.
	std::vector<int> m_EffectPicks;	//!< The Weapon State tab picks seen by the last effects update: a change re-sends the attached models.

	/** A step with a "delay", waiting for its time. Dropped when the sequence changes or starts over. */
	struct PendingEffectStep
	{
		const ClientEffectStep* pStep = nullptr;
		float flDue = 0;
		int iRightHand = 1;
	};

	std::vector<PendingEffectStep> m_PendingSteps;
	int m_iEffectHand = -1;			//!< cl_righthand seen by the last effects update, -1 = none yet.

	bool m_bSpawner = false;			//!< A Spawner step is running (stops when the sequence changes).
	ClientEffectStep m_Spawner;
	float m_flSpawnerNext = 0;
	size_t m_iSpawnerSet = 0;
	std::string m_LastSkipSprite;	//!< The helper's +20: the sprite the last bSkipIfLast step added.

	/**
	*	A sound repeated on a timer, told apart by its sample and channel; several run at once. (The game's idle sound: sample
	*	+392, interval +424, next play time +388.)
	*/
	struct Loop
	{
		std::string sample;
		int iChannel = 0;
		float flInterval = 0;
		float flVolume = 1;
		int iPitchMin = 100;
		int iPitchMax = 100;
		float flNext = 0;
	};

	std::vector<Loop> m_Loops;

	/**
	*	The data of an attached model or a view model part (its own <model stem>.client.json / .server.json): its variables join
	*	this entity's under its name, its effects run for the sequence that model plays.
	*/
	struct AttachedModelConfig
	{
		std::string model;
		std::vector<ClientSequenceEffect> effects;
	};

	std::map<std::string, AttachedModelConfig> m_AttachedConfigs;	//!< By the model name of the step or part; no effects = none.

	void LoadAttachedModelConfig( const std::string& modelName );
	void RunAttachedModelEffects( const std::string& modelName, int iSequence, int iRightHand, const studiohdr_t* pHdr, bool bStartedOver = false );

	/**
	*	Shows, hides and switches the attached models by the variables' values now.
	*/
	void UpdateAttachedModels( int iRightHand );
	void RunSequenceEffects( int iRightHand );

	/**
	*	ClientConditionsHold for a test repeated every frame: variables that are random now are left out.
	*/
	bool SteadyConditionsHold( const std::vector<ClientCondition>& conditions, const std::map<std::string, ClientValue>& values ) const;

	studiomdl::CStudioModel* GetShellModel( const std::string& name );
	sprite::msprite_t* GetEffectSprite( const std::string& name );
	void UpdateShells( float flTime );
	void DrawShells( const studiomdl::CModelRenderInfo& baseInfo, renderer::DrawFlags_t flags );
	void RunEffectStep( const ClientEffectStep& step, int iRightHand );
	void ClearClientEffects();

	//The flash being drawn, a tempent of 0.01 s in the game: drawn for at least one frame.
	studiomdl::MuzzleFlash m_MuzzleFlash;
	bool m_bMuzzleFlash = false;
	bool m_bMuzzleFlashDrawn = false;
	float m_flMuzzleFlashEnd = 0;

	//Muzzle tempents of the view model option styles 1-4 (the guitar's music notes), moved in Draw.
	std::vector<studiomdl::SpriteTempEnt> m_SpriteTempEnts;
	std::vector<studiomdl::SpriteTempEnt>* m_pTempEntTarget = nullptr;	//!< Where the effect steps put their sprites (a part's list while its effects run), null = m_SpriteTempEnts.
	void UpdateSpriteTempEntList( std::vector<studiomdl::SpriteTempEnt>& list, float flFrameTime, float flTime );
	float m_flSpriteTempEntTime = -1;	//!< Time of the last update, -1 = none yet.
	std::vector<studiomdl::SparkParticle> m_Sparks;	//!< Event 5002 spark shower particles.
	float m_flSparkTime = -1;
	void UpdateSparks( float flTime );

	std::map<int, sprite::msprite_t*> m_MuzzleSprites;	//!< sprites/muzzleflash<index + 1>.spr by the engine's index, loaded when first needed.

	sprite::msprite_t* GetMuzzleSprite( int iIndex );
	void FreeMuzzleSprites();

	/**
	*	Moves, animates and removes the muzzle tempents up to flTime, as client.dll HUD_TempEntUpdate does with the
	*	callbacks hw.dll sets (sub_180911120: circle and rise, sub_1809111E0: rise).
	*/
	void UpdateSpriteTempEnts( float flTime );

	std::array<studiomdl::BodyPartUVScroll, studiomdl::MAX_UVSCROLL_BODYPARTS> m_BodyPartUVScroll{};
	std::array<std::string, studiomdl::MAX_UVSCROLL_BODYPARTS> m_BodyPartUVScrollNotes;

	util::JsonValue m_ClientData;	//!< The data files of the model (see ModelData.h), null if none.
	util::JsonValue m_ServerData;
	util::JsonValue m_EngineData;

	std::string m_ClientConfigFile;		//!< The json of m_ClientData, empty if none.
	std::string m_ClientConfigWeapon;	//!< The model's "note" and the metadata's of that json, for display.
	std::string m_ClientConfigSource;
	std::string m_ServerConfigFile;
	std::string m_ServerConfigSource;

	std::vector<modeldata::Row> m_DataRows;

	/** Finds and reads the model's client, server and engine json. */
	void LoadDataFiles();

	/**
	*	Sets the entity up from the client and server data of the model, or of the selected variant; both files' lists are
	*	combined, the client's entries first.
	*/
	void LoadModelData();

	void ReadViewModelParts( const util::JsonValue& entry, const std::string& jsonFile );

	float GetViewModelPartFrame( const ViewModelPart& part, int& iSequence ) const;

public:
	size_t GetViewModelPartCount() const { return m_ViewModelParts.size(); }

	std::vector<ViewModelPart>& GetViewModelParts() { return m_ViewModelParts; }
	const std::vector<ViewModelPart>& GetViewModelParts() const { return m_ViewModelParts; }

	/**
	*	Scroll speed of a bodypart (0 to MAX_UVSCROLL_BODYPARTS - 1), and its note from the json.
	*/
	studiomdl::BodyPartUVScroll GetBodyPartUVScroll( int iBodyPart ) const;
	const std::string& GetBodyPartUVScrollNote( int iBodyPart ) const;
	void SetBodyPartUVScroll( int iBodyPart, int iU, int iV );

	/**
	*	Whether any bodypart scrolls.
	*/
	bool HasBodyPartUVScroll() const;

	/**
	*	Runs a muzzle event of the model: its flash and the shot (fire sounds, shell, smoke) it stands for, as the "weaponFire"
	*	entries change it. The game plays those from the fire event, once per bullet; the viewer uses the mdl's muzzle events.
	*	@param bFlash Whether a muzzle flash may be drawn.
	*/
	void HandleMuzzleEvent( const CAnimEvent& event, bool bFlash, bool bViewModel, int iRightHand );

	/**
	*	Runs the delayed shots that are due and the shots "weaponFire" entries add at the start of a sequence.
	*/
	void UpdateShots( bool bFlash, bool bViewModel, int iRightHand );

	/**
	*	Finds the first muzzle event (5001...) in the model's sequences (lowest sequence index first).
	*	@return true when there is one; iEvent and pszOptions are filled in.
	*/
	bool FindFirstMuzzleEvent( int& iEvent, const char*& pszOptions ) const;

	const std::vector<ClientVariable>& GetClientVariables() const { return m_ClientVariables; }

	/**
	*	The events and effects of the model, its parts and its attached models, for display.
	*/
	const std::vector<modeldata::Row>& GetDataRows() const { return m_DataRows; }

	const std::vector<ClientSmoke>& GetClientSmokes() const { return m_ClientSmokes; }

	/**
	*	Runs the "effects" of the current sequence when it is not the one they last ran for, as the weapons' think
	*	does with the view model's animation.
	*/
	void UpdateSequenceEffects( int iRightHand );

	void UpdateSpawner( float flTime );

	/**
	*	Plays the repeated sounds that are due (the weapon's idle sound think, client.dll sub_180F55C80; a server sound repeated
	*	on a timer).
	*/
	void UpdateLoopSounds( float flTime );

	/**
	*	Stops a sample the effects started (the game's engine StopSound); an empty one = every sound on the channel. The viewer
	*	entity plays and stops sounds.
	*/
	virtual void StopClientSample( const std::string& sample, int iChannel ) {}

	/**
	*	Plays a sample of an event or effect.
	*/
	virtual void PlayClientSample( const std::string& sample, float flVolume, int iPitch, int iChannel ) {}

	/**
	*	The length of a sample in seconds at pitch 100, 0 if it can't be read.
	*/
	virtual float GetClientSampleDuration( const std::string& sample ) { return 0; }

	/**
	*	Picks a settable value of a variable for the next shots, -1 = automatic (by sequence, else default).
	*/
	void SetClientVariablePick( size_t uiVariable, int iPicked );

	/**
	*	The ids of the weapons that draw the model itself: the "gameId" sets of the client, server and engine data, then those of
	*	the weapons/*.json records (hw.dll sub_180B51180) with it as one of their own v, p, w or s models.
	*/
	std::vector<int> GetBaseGameIds() const;

	/**
	*	The variables' values for one shot (random ones rolled now), by name.
	*	@param model An attached model or part: its own variables over the main model's; the sequence it plays is for their rules.
	*/
	std::map<std::string, ClientValue> EvaluateClientVariables( const std::string& model = {}, int iSequence = -1, const char* pszLabel = "" ) const;

	/**
	*	Whether all of these "when" conditions hold for these values (an unknown variable fails; none = true).
	*/
	static bool ClientConditionsHold( const std::vector<ClientCondition>& conditions, const std::map<std::string, ClientValue>& values );

	/**
	*	Whether the event id is a muzzle event of client.dll HUD_StudioEvent: 5001, 5011 ... 5191, attachment
	*	(event - 5000) / 10. The viewer also plays the json's fire sounds there.
	*/
	static bool IsMuzzleEvent( const int iEvent )
	{
		return iEvent >= 5001 && iEvent <= 5191 && iEvent % 10 == 1;
	}

	/**
	*	Starts the muzzle flash of a muzzle event, as the client's HUD_StudioEvent does with the mdl option: atoi(option),
	*	+10000 on the view model, + iOptionAdd (a "weaponFire" entry's muzzleOptionAdd); the engine call decodes it (units digit = the sprite index,
	*	file sprites/muzzleflash<index + 1>.spr, tens digit = scale / 10, hundreds digit 1 = no roll), draws a random
	*	frame at a random roll. View model styles 1-4 (thousands digit) make a moving tempent instead, e.g. music notes.
	*/
	void TriggerMuzzleFlash( int iEvent, const char* pszOptions, bool bViewModel, ShellTempEnt* pShell = nullptr, int iOptionAdd = 0 );
	void TriggerShellEffectEvent( int iEvent, const char* pszOptions, ShellTempEnt& shell );

	/**
	*	The frame of a view effect model's animation now.
	*/
	float GetShellFrame( const ShellTempEnt& shell ) const;

	/**
	*	Dispatches the animation events of the attached view models (hw.dll animates them as model entities, so their
	*	muzzle and sound events run like the weapon's): the flash comes at their own attachment.
	*/
	void DispatchShellEvents();

	/** The view model parts animate as entities of their own: their events (sounds, muzzle flashes, effect events) and the effects of their json. */
	void DispatchPartEvents( int iRightHand );

	/**
	*	A sound event (5004 ...) of an attached view model.
	*/
	virtual void HandleShellSoundEvent( const CAnimEvent& event ) {}


	/**
	*	Starts the effect of a '#' client event (game/EffectEvents.h), as hw.dll R_MuzzleFlash2 does: a sprite tempent
	*	at attachment (event - 5000) / 10, or following the option's X attachment. Does nothing for other events.
	*/
	void TriggerEffectEvent( int iEvent, const char* pszOptions );

	/**
	*	Event 5002 (client.dll efx +272): a shower of atoi( option ) spark particles at attachment 0.
	*/
	void TriggerSparkEvent( int iEvent, const char* pszOptions );

	const std::string& GetClientConfigFile() const { return m_ClientConfigFile; }
	const std::string& GetClientConfigWeapon() const { return m_ClientConfigWeapon; }
	const std::string& GetClientConfigSource() const { return m_ClientConfigSource; }

	/**
	*	Loads a model as a new part. modelName is a file path or a game path ("models/v_x_parts.mdl").
	*	@return Whether the model was found and loaded.
	*/
	bool AddViewModelPart( const std::string& modelName );

	void RemoveViewModelPart( size_t uiIndex );

	/**
	*	Applies states[ iState ] to the part and restarts its animation; -1 keeps the current values as a custom state.
	*/
	void SetViewModelPartState( size_t uiIndex, int iState );

	/**
	*	Restarts the part's animation (the game sets the start time whenever it changes the record).
	*/
	void RestartViewModelPart( size_t uiIndex );

public:
	/**
	*	A record of hw.dll's hand texture table (off_18175B0F0): the model texture it replaces and the suffix of the
	*	replacement in gfx/tattoo; a texture of height matchHeight gets coordinate size width x height.
	*/
	using HandTextureType = cso::HandTextureType;

	/**
	*	A row of gfx/tattoo/tattoo.cso: characters (negative id) and tattoo items have their own hand textures,
	*	gfx/tattoo/<resource>_<type file>.
	*/
	using CharacterHands = cso::CharacterHands;

	/**
	*	The character hands table, shared by all models: data/csomv/character_hands.json or the game tables.
	*/
	using CharacterHandsTable = cso::CharacterHandsTable;

	/**
	*	A model texture the hand table matched, and what was applied to it.
	*/
	struct HandTextureMatch
	{
		int iTexture = -1;
		int iType = -1;			//!< Matched record.
		int iUsedType = -1;		//!< Record whose file was found (the game tries the others if the matched one is missing), -1 = none.
		std::string resolved;
		bool bSizeChanged = false;	//!< Texture height was the record's iMatchHeight: coordinates use its size.
	};

	/**
	*	A variant of the model ("models" entries with a "basePath"): a model name without a file of its own, drawn with this
	*	model. The engine data lists hw.dll's table of them; its textures are renamed to <texturePrefix><texture name>
	*	(models/texture/; a texture whose renamed file is missing stays the model's).
	*/
	struct EngineSkinModel
	{
		std::string model;			//!< Game path of the variant, e.g. "models/v_19s1usas12.mdl".
		std::string texturePrefix;	//!< e.g. "@19s1usas12_"; empty = same textures.
		std::vector<int> weaponIds;	//!< Item.csv InGameIDs using the variant (a set), may be empty.
		std::string note;
		std::string label;			//!< For the UI: model file name, prefix and weapon names (Item.csv).
	};

	/**
	*	A texture the applied skin model renamed, and the file found for it.
	*/
	struct EngineSkinTexture
	{
		int iTexture = -1;
		std::string name;			//!< <texturePrefix><texture name>.
		std::string resolved;		//!< Empty if not found (the model's texture is drawn).
	};

private:
	std::vector<EngineSkinModel> m_EngineSkinModels;
	std::vector<EngineSkinTexture> m_EngineSkinTextures;
	int m_iEngineSkinModel = -1;	//!< Applied skin model (index), -1 = none.
	std::string m_EngineConfigFile;
	std::string m_EngineConfigSource;

	/**
	*	Lists the variants: the entries of the engine, client and server data, then the weapon data's run-time skin models.
	*/
	void LoadVariants();

	/** Game path of the selected variant, empty for the model itself. */
	std::string GetVariantPath() const;

	/**
	*	Makes the built-in "gameId" variable (first in the list) for the model or its selected variant: one choice per id, named
	*	from the install's Item.csv, the first is the default. Removed when there are no ids.
	*/
	void UpdateGameIdVariable();

	void ApplyEngineSkinModel();

public:
	const std::string& GetServerConfigFile() const { return m_ServerConfigFile; }
	const std::string& GetServerConfigSource() const { return m_ServerConfigSource; }

	const std::vector<EngineSkinModel>& GetEngineSkinModels() const { return m_EngineSkinModels; }
	const std::vector<EngineSkinTexture>& GetEngineSkinTextures() const { return m_EngineSkinTextures; }
	const std::string& GetEngineConfigFile() const { return m_EngineConfigFile; }
	const std::string& GetEngineConfigSource() const { return m_EngineConfigSource; }

	int GetEngineSkinModel() const { return m_iEngineSkinModel; }

	/**
	*	Selects a variant by index (-1 = the model itself): its textures, its weapon ids and the settings it has of its own.
	*/
	void SetEngineSkinModel( int iIndex );

	/**
	*	Whether the weapon the Weapon State tab's "In-game" stands at is a melee weapon: Item.csv "Category" 11.
	*	False without a weapon id, or when Item.csv was not found or does not list the id.
	*/
	bool IsMeleeWeapon() const;

private:
	std::vector<WeaponPaint> m_WeaponPaints;
	std::string m_WeaponPaintFile;
	std::string m_WeaponPaintFilter;	//!< What the weapon id and skin model did to the list, for the UI; empty if nothing.
	int m_iWeaponPaint = 0;		//!< Applied paint id, 0 = none.

	/**
	*	The weapon id the Weapon State tab's "In-game" stands at (picked, else the default), 0 if the data has none.
	*/
	int GetSelectedWeaponId() const;

	/**
	*	Reads the paint list again for the selected weapon id and skin model, keeps the applied paint if still listed.
	*/
	void RefillWeaponPaints();

	std::vector<HandTextureMatch> m_HandMatches;

	std::vector<int> m_EnvMapPreviews;	//!< By raw texture index, empty if none; see SetEnvMapPreview.

	std::vector<studiomdl::TextureOverride> m_TextureOverrides;
	std::vector<GLuint> m_OverrideTextures;		//!< Owned textures and cube maps of the overrides.
	std::vector<GLuint> m_OverrideCubeTextures;

	/**
	*	Reads the paints: <model file stem>.weaponpaint.json next to the model, data/csomv/weaponpaints/, then the game table.
	*/
	void LoadWeaponPaintConfig();

	void FreeTextureOverrides();

	/**
	*	Builds the texture overrides from the applied paint and the selected character hands.
	*/
	void RebuildTextureOverrides();

	void ApplyWeaponPaint();
	void ApplyCharacterHands();
	void ApplyEnvMapPreviews();

	/**
	*	Reads the part's paints (<part file stem>.weaponpaint.json or the game table), looked up like the main model's.
	*/
	void LoadViewModelPartPaintConfig( ViewModelPart& part );

	/**
	*	Builds the part's texture overrides from the main model's applied paint.
	*/
	void RebuildViewModelPartOverrides( ViewModelPart& part );

public:
	const std::vector<WeaponPaint>& GetWeaponPaints() const { return m_WeaponPaints; }
	const std::string& GetWeaponPaintFile() const { return m_WeaponPaintFile; }
	const std::string& GetWeaponPaintFilter() const { return m_WeaponPaintFilter; }

	int GetWeaponPaint() const { return m_iWeaponPaint; }

	/**
	*	Applies a paint by id (0 = none). The choice is kept for the next model that has the same paint.
	*/
	void SetWeaponPaint( int iId );

	void ReloadWeaponPaintConfig();

	/**
	*	Whether the paint list leaves the weapon's paint list (data/csomv/metadata/WeaponPaints.json, else
	*	WeaponPaint_ItemID.csv) aside and shows every paint the model has textures for. Shared by every model, not saved.
	*/
	static bool IsIgnoringWeaponPaintItems();

	static void SetIgnoreWeaponPaintItems( bool bIgnore );

	/**
	*	Reads the paint list again (after SetIgnoreWeaponPaintItems), keeps the applied paint if still listed.
	*/
	void RefillWeaponPaintList() { RefillWeaponPaints(); }

	/**
	*	Where the weapon paint json of this model goes: <model file stem>.weaponpaint.json next to the model, or in
	*	data/csomv/weaponpaints/ for a model opened from the archives.
	*/
	std::string GetDefaultWeaponPaintFile() const;

	/**
	*	The character hands table: loaded once per mounted install, from data/csomv/character_hands.json, else the game tables.
	*/
	static const CharacterHandsTable& GetCharacterHandsTable();

	/**
	*	Reads the character hands table again.
	*/
	void ReloadCharacterHandsTable();

	/**
	*	The selected character or tattoo (resource name, empty = none), shared by every model.
	*/
	static const std::string& GetCharacterHands();
	void SetCharacterHands( const std::string& resource );

	const std::vector<HandTextureMatch>& GetHandTextureMatches() const { return m_HandMatches; }

	/**
	*	What is drawn instead of a texture of the model (raw index), or null if nothing replaces it.
	*/
	const studiomdl::TextureOverride* GetTextureOverride( int iTexture ) const
	{
		return iTexture >= 0 && static_cast<size_t>( iTexture ) < m_TextureOverrides.size() ? &m_TextureOverrides[ iTexture ] : nullptr;
	}

	static const int ENVMAP_PREVIEW_OFF = -2;	//!< No preview: the texture's own environment map.
	static const int ENVMAP_PREVIEW_NONE = -1;	//!< Preview without an environment map.

	/**
	*	Live preview of another environment map on a texture (the "@NNN" token of a texture name can't be edited): token
	*	id 0..99, ENVMAP_PREVIEW_NONE or ENVMAP_PREVIEW_OFF. Applied over weapon paints and hands; never saved.
	*/
	int GetEnvMapPreview( int iTexture ) const;
	void SetEnvMapPreview( int iTexture, int iTokenId );

	/**
	*	Gets the part's current frame and sequence for drawing (and the panel's frame display).
	*/
	float GetViewModelPartFrame( size_t uiIndex, int& iSequence ) const
	{
		return GetViewModelPartFrame( m_ViewModelParts[ uiIndex ], iSequence );
	}

public:
	/**
	*	Gets the model.
	*/
	studiomdl::CStudioModel* GetModel() const { return m_pModel; }

	/**
	*	Sets the model.
	*/
	void SetModel( studiomdl::CStudioModel* pModel );

	/**
	*	Gets the number of frames that the current sequence has.
	*/
	int GetNumFrames() const;

	/**
	*	Gets the current sequence index.
	*/
	int GetSequence() const { return m_iSequence; }

	/**
	*	Sets the current sequence.
	*	@param iSequence Sequence to use.
	*	@return Sequence that is currently used.
	*/
	int SetSequence( const int iSequence );

	/**
	*	Gets info from the current sequence.
	*	@param flFrameRate The sequence's frame rate.
	*	@param flGroundSpeed How fast the entity should move on the ground during this sequence.
	*/
	void GetSequenceInfo( float& flFrameRate, float& flGroundSpeed ) const;

	/**
	*	Gets the bodygroup.
	*/
	int GetBodygroup() const { return m_iBodygroup; }

	/**
	*	Sets the value for the given bodygroup.
	*	@param iBodygroup Bodygroup to set.
	*	@param iValue Value to set.
	*	@return Value that is currently used, or -1 if the bodygroup was invalid, or if the value was not changed.
	*/
	int SetBodygroup( const int iBodygroup, const int iValue );

	/**
	*	Gets the current skin.
	*/
	int GetSkin() const { return m_iSkin; }

	/**
	*	Sets the current skin.
	*	@param iSkin Skin to use.
	*	@return Skin that is currently used.
	*/
	int SetSkin( const int iSkin );

	/**
	*	Gets the given controller by index. This is the stored value, not the computed value.
	*	@param iController Controller to get.
	*/
	byte GetControllerByIndex( const int iController ) const;

	/**
	*	Gets the given controller value. The value is computed for the associated bone controller.
	*	@param iController Controller value to get.
	*/
	float GetControllerValue( const int iController ) const;

	/**
	*	Sets the controller value. The value is processed into a value that is in the range [0, 255].
	*	@param iController Controller to set.
	*	@param flValue Value to set.
	*	@return The value that was set, or flValue if the controller index is out of bounds.
	*/
	float SetController( const int iController, float flValue );

	/**
	*	Gets the mouth controller. This is the stored value, not the computed value.
	*/
	byte GetMouth() const { return m_uiMouth; }

	/**
	*	Sets the mouth controller value. The value is processed into a value that is in the range [0, 255]
	*	@param flValue Value to set.
	*	@return The value that was set.
	*/
	float SetMouth( float flValue );

	/**
	*	Gets the given blender by index. This is the stored value, not the computed value.
	*	@param iBlender Blender to get.
	*/
	byte GetBlendingByIndex( const int iBlender ) const;

	/**
	*	Gets the given blender value. The value is computed for the associated blender.
	*	@param iBlender Blender value to get.
	*/
	float GetBlendingValue( const int iBlender ) const;

	/**
	*	Sets the given blender's value.
	*	@param iBlender Blender to set.
	*	@param flValue Value to set.
	*	@return The value that was set, or 0 if the blender index is out of bounds.
	*/
	float SetBlending( const int iBlender, float flValue );

	/**
	*	Gets the last event check. This is the end of the range used to check for animation events the last time DispatchAnimEvents was called.
	*/
	float GetLastEventCheck() const { return m_flLastEventCheck; }

	/**
	*	Gets the last time this entity advanced its frame.
	*/
	float GetAnimTime() const { return m_flAnimTime; }

	StudioLoopingMode GetLoopingMode() const { return m_LoopingMode; }

	void SetLoopingMode(StudioLoopingMode value)
	{
		m_LoopingMode = value;
	}

	studiomdl::StudioAnimScaleMode GetAnimScaleMode() const { return m_AnimScaleMode; }

	void SetAnimScaleMode( studiomdl::StudioAnimScaleMode value )
	{
		m_AnimScaleMode = value;
	}

	/**
	*	Extracts the bounding box from the current sequence.
	*/
	void ExtractBbox( glm::vec3& vecMins, glm::vec3& vecMaxs ) const;

	/**
	*	Gets a model by body part.
	*/
	mstudiomodel_t* GetModelByBodyPart( const int iBodyPart ) const;

	/**
	*	Computes a list of meshes that use the given texture.
	*/
	MeshList_t ComputeMeshList( const int iTexture ) const;
};

#endif //GAME_CSTUDIOMODELENTITY_H