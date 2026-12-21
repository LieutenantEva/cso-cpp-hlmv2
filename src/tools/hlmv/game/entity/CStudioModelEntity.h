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

namespace util
{
class JsonValue;
}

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
		int iBodygroup = 0;
		int iSkin = 0;				//!< -1: the main model's skin (sfboomerang parts copy it).
		float flFrame = 0;			//!< Start frame.
		float flFrameRate = 1.0f;	//!< 0 holds flFrame (alteration ammogun gauge).
	};

	/**
	*	A model drawn together with this one, like the game's view model parts (ISharedDataMgr::ViewModelParts slots,
	*	or the view entity's own parts fields, e.g. models/v_roboarm_parts.mdl). The game picks them in client code per
	*	weapon, so the viewer reads them from "viewModelParts" in <model file stem>.client.json next to the model, or
	*	in data/csomv/clients/ (the configs extracted from client.dll).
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
	*	One input of the client's fire handlers ("variables" in the client json), e.g. an event_args_t field, a random
	*	roll or the weapon's mode. Its value for a shot: a new roll if "random", else the value picked in the Misc tab,
	*	else the first "bySequence" rule whose label pattern matches the current sequence, else "default".
	*/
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

	struct ClientVariable
	{
		std::string name;
		std::string note;
		ClientValue defaultValue;

		struct Choice
		{
			ClientValue value;
			std::string label;
		};

		std::vector<Choice> values;		//!< Settable values for the Misc tab.

		bool bRandom = false;			//!< RandomLong( iRandomMin, iRandomMax ), rolled once per shot.
		int iRandomMin = 0;
		int iRandomMax = 0;

		struct SequenceRule
		{
			SequenceSpec sequence;		//!< The sequence the rule is for: an index, or a label pattern.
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
	*	A fire sound the client plays for the weapon ("sounds" in the client json), played at the model's muzzle events
	*	when all its "when" conditions hold.
	*/
	struct ClientSound
	{
		std::string eventName;		//!< The client's fire event name ("usp", "deagled_left").
		std::string sample;			//!< Sound path relative to the sound directory.
		std::vector<ClientCondition> conditions;	//!< "when", empty = always.
		int iMuzzleEvent = 0;		//!< Plays only at this muzzle event (dual weapons: one per gun), 0 = at any.
		int iChannel = 0;			//!< Engine channel (CHAN_*), "channel", default CHAN_AUTO.
		float flVolume = 1.0f;
		int iPitchMin = 100;
		int iPitchMax = 100;
		std::string pitchAdd;		//!< "pitchAdd": pitch = iPitchMin + this variable's value instead of a random pitch.
	};

	/**
	*	A shell the client's fire handler ejects for the local player ("shells" in the client json), at the same muzzle events
	*	as the sounds: EV_GetDefaultShellInfo (client.dll sub_1814460F0) gives the velocity, the handler replaces the origin
	*	with a view model attachment and may scale the velocity, EV_EjectBrass (sub_181445FB0) makes the tempent through
	*	efx R_TempModel (hw.dll sub_18090DD10) and HUD_TempEntUpdate (client.dll) moves it.
	*/
	struct ClientShell
	{
		std::string eventName;
		std::vector<ClientCondition> conditions;	//!< "when", empty = always.
		int iMuzzleEvent = 0;			//!< Only at this muzzle event, 0 = at any.
		std::string model;				//!< "models/pshell.mdl".
		int iAttachment = 1;			//!< View model attachment the shell starts at.
		int iBounce = 1;				//!< R_TempModel sound type: 0 = no spin, 1 = shell, 2 = shotgun shell.
		int iSpin = 1;					//!< EV_EjectBrass multiplies the random angular velocity by this.
		int iSequenceMin = 0;			//!< The tempent's sequence is RandomLong( min, max ) (the frame stays 0).
		int iSequenceMax = 0;
		std::vector<std::string> sequenceNames;	//!< Instead of min / max: one of these sequence names, picked at random.
		float flSide[ 2 ] = { 1, -1 };	//!< Sign of the sideways speed along the view's right: cl_righthand 0, other values.
		int iRoll[ 2 ] = { 0, 0 };		//!< Quarter turn of the view's right / up axes before the velocity: 0 none,
										//!< 1 right = -up and up = right, -1 right = up and up = -right; cl_righthand 0, other values.
		float flVelocityScale = 1;		//!< The handler's velocity scale (all axes)...
		float flUpAdd = 0;				//!< ...and what it adds to the vertical speed after.
	};

	/**
	*	Gun smoke the client's fire handler makes ("smoke" in the client json), at the same muzzle events as the shells:
	*	each puff is one call of client.dll sub_180ED95A0 (CS 1.6 EV_HLDM_CreateSmoke) from a view model attachment along
	*	the view's forward. The handlers make it only while the client command "gunsmoke" has toggled it on
	*	(byte_182D1E8F8, off at start); "obey_cvar": false would be a call without that test.
	*/
	struct ClientSmokePuff
	{
		int iType = 3;					//!< 0/1 black_smoke1-4 (grows, fades), 2 wall_puff1-4, 3 pistol_smoke1-2, 4 rifle_smoke1-3.
		int iSpeed = 0;					//!< Along the forward; the game adds RandomLong(0,5) when not 0.
		float flScale = 0;				//!< The sprite scale is this + RandomFloat(0, this / 2).
		glm::vec3 vecColor{ 255.0f };	//!< Render color 0-255.
		float flFrameRate = 10;			//!< Sprite frames per second; it lives one pass of its frames.
		bool bWind = false;				//!< Drifts with the shared wind (sub_180EE1770) as it rises.
		float flForwardVelocity = 0;	//!< "forwardVelocity": the base velocity the handler passes = forward * this (+ the player's).
	};

	struct ClientSmoke
	{
		std::string eventName;
		std::vector<ClientCondition> conditions;	//!< "when", empty = always.
		int iMuzzleEvent = 0;			//!< Only at this muzzle event, 0 = at any.
		int iAttachment = 0;			//!< View model attachment the puffs start at.
		bool bObeyCvar = true;			//!< "obey_cvar": only while the viewer's gunsmoke cvar is on.
		float flForward = 0;			//!< "forward": the puffs start this far along the view's forward from the attachment.
		bool bRandomScale = false;		//!< "randomScale": [ min, max ] drawn once per shot and added to each puff's scale.
		float flRandomScale[ 2 ] = { 0, 0 };
		std::vector<ClientSmokePuff> puffs;
	};

	/**
	*	The game file a data json was read from, its "type" key: "client" (client.dll, clients/<stem>.client.json),
	*	"hw" (hw.dll, engines/<stem>.engine.json), "mp" (mp.dll, servers/<stem>.server.json).
	*/
	enum class DataType
	{
		Client,
		Hw,
		Mp
	};

	static const char* GetDataTypeName( DataType type );

	/**
	*	Checks a data json's "type" against the kind it was looked up as. A missing key is accepted (hand-made files);
	*	another type is a warning and the file is not used.
	*/
	static bool CheckDataType( const util::JsonValue& root, DataType expected, const std::string& jsonFile );

	/**
	*	One step of a "sequenceEffects" entry: what a weapon's client code does when the view model's sequence changes.
	*/
	struct ClientEffectStep
	{
		enum class Type
		{
			Attach,		//!< ISharedDataMgr +1680 command 0: sprites following attachments (hw.dll sub_180910070, type 2).
			AttachModel,	//!< +1680 command 0, type 1: a model at the view origin playing a sequence (sub_180910070 case 1).
			Remove,		//!< +1680 command 2 (attach effects without flag 0x10) or 1 ("all").
			LoopSound,	//!< The weapon's idle sound (client.dll sub_180F55D10 + vfuncs +1192 / +1176).
			StopSound,	//!< Stops the idle sound, or the named samples (the engine's StopSound, e.g. the water pistol's fire).
			Sound		//!< One sound, picked at random from samples (e.g. the server's shotgun insert sound, mp.dll sub_181958D60).
		};

		Type type = Type::Attach;

		std::string sprite;
		std::string leftHandSprite;		//!< Used instead when cl_righthand is 0.
		int iAttachment = 0;			//!< Flag 1: this attachment; else attachments 0 to iAttachment - 1.
		float flScale = 0.1f;
		float flFrameRate = 10;
		int iFlags = 0;					//!< The game's flags (1 one attachment, 4 keep others, 0x10 persistent, 0x20 once, 0x40 random frame, 0x80 alpha).
		float flLife = 0;				//!< Seconds, 0 = until removed.
		int iSequenceMin = 0;			//!< AttachModel: the model's sequence is RandomLong( min, max ).
		int iSequenceMax = 0;
		std::vector<std::string> sequenceNames;	//!< Instead of min / max: one of these sequence names, picked at random.
		bool bSkipIfLast = false;		//!< Not added when it is the sprite the last such step added (the weapon remembers it until deployed).

		bool bRemoveAll = false;

		std::string sample;
		float flInterval = 0;			//!< Seconds between plays.
		bool bRepeat = true;			//!< Plays again every flInterval, else once.
		bool bContinue = false;			//!< Keeps an idle sound of the same sample that is running instead of restarting it.

		std::vector<ClientCondition> conditions;	//!< "when": the step runs only if all hold (checked when its entry runs).

		std::vector<std::string> samples;	//!< Sound: one of these at random; StopSound: the samples to stop.
		int iChannel = 0;				//!< Sound / StopSound with samples: engine channel (CHAN_*), "channel", default CHAN_AUTO.
		float flVolume = 1;
		int iPitchMin = 100;
		int iPitchMax = 100;
	};

	struct ClientSequenceEffect
	{
		std::vector<SequenceSpec> sequencePatterns;	//!< Sequences by index or label pattern.
		std::vector<ClientEffectStep> steps;
		bool bEveryLoop = false;	//!< Runs again each time the sequence starts over (the game sends the animation again).
		std::vector<ClientCondition> conditions;	//!< "when": the entry runs only if all hold when its sequence starts.
		DataType source = DataType::Client;	//!< The json it came from (mp: <stem>.server.json, merged after the client's).
	};

private:
	std::vector<ViewModelPart> m_ViewModelParts;

	std::vector<ClientSound> m_ClientSounds;
	std::vector<ClientVariable> m_ClientVariables;

	/**
	*	"muzzleOptionAdd" of the client json: what client.dll HUD_StudioEvent adds to the mdl's muzzle option for this
	*	weapon id (e.g. 900003); the first entry whose "when" holds counts.
	*/
	struct ClientMuzzleOptionAdd
	{
		std::vector<ClientCondition> conditions;
		int iAdd = 0;
	};

	std::vector<ClientMuzzleOptionAdd> m_MuzzleOptionAdds;
	std::vector<int> m_MuzzleSkipEvents;	//!< "muzzleSkipEvents": muzzle events the client ignores for this weapon id.
	struct ShotSkipEvent
	{
		SequenceSpec sequence;		//!< The sequence: an index, or a label pattern.
		int iEvent = -1;			//!< The event's index in the sequence's list.
	};

	std::vector<ShotSkipEvent> m_ShotSkipEvents;	//!< "shotSkipEvents": the muzzle events that are an extra flash of a shot, not a shot.
	std::vector<SequenceSpec> m_ShotSequences;	//!< "shotSequences": sequences whose start stands for a shot (mdls without muzzle events).
	std::vector<bool> m_ShotForceFlash;	//!< Parallel to m_ShotSequences: "forceDrawMuzzleFlash" of that entry (default false).
	bool m_bShotForceFlash = false;	//!< The entry CheckShotSequence last matched has "forceDrawMuzzleFlash".
	int m_iShotSequence = -1;	//!< Sequence CheckShotSequence last saw.
	float m_flShotFrame = 0;
	std::vector<SequenceSpec> m_EmptySequences;	//!< "emptySequences": the "shoot empty" sequences (labels, '*' = any text).
	int m_iEmptySequence = -1;	//!< Sequence CheckEmptySequence last saw.
	float m_flEmptyFrame = 0;

	std::vector<ClientShell> m_ClientShells;
	std::vector<ClientSmoke> m_ClientSmokes;
	std::vector<ClientSequenceEffect> m_SequenceEffects;

	//The wind of the smoke callback sub_180EE1770 (client.dll globals: speed dword_1829C22BC / 22C0, direction
	//dword_18239679C / 686C), shared by all puffs.
	float m_flSmokeWind[ 2 ] = { 0, 0 };
	int m_iSmokeWindDir[ 2 ] = { 0, 0 };
	void SmokeThink( studiomdl::SpriteTempEnt& tempEnt, float flFrameTime );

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
		bool bView = false;				//!< A view effect: stays at the view origin, no gravity, plays its sequence.
		float flStart = 0;
		float flFrameRate = 1;
		float flDie = 0;
		float flLastFrame = -1;			//!< View effect: the frame its animation events were last dispatched for, -1 = none yet.
		studiomdl::MuzzleFlash muzzleFlash;	//!< View effect: the flash of its own muzzle events, at its own attachment.
		bool bMuzzleFlash = false;
		bool bMuzzleFlashDrawn = false;
		float flMuzzleFlashEnd = 0;
	};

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
	std::vector<int> m_EffectPicks;	//!< The Misc picks seen by the last effects update: a change re-sends the attached models.
	std::string m_LastSkipSprite;	//!< The helper's +20: the sprite the last bSkipIfLast step added.

	//The weapon's idle sound: sample (+392), interval (+424), repeat (+428), played (+429), next play time (+388, < 0 = stopped).
	std::string m_LoopSample;
	float m_flLoopInterval = 0;
	bool m_bLoopRepeat = false;
	bool m_bLoopPlayed = false;
	float m_flLoopNext = -1;
	int m_iLoopChannel = 0;			//!< The idle sound is a local sound (CHAN_AUTO); a loopSound step may name another channel...
	float m_flLoopVolume = 1;		//!< ...volume...
	int m_iLoopPitchMin = 100;		//!< ...and pitch range (a new pitch each play).
	int m_iLoopPitchMax = 100;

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

	std::string m_ClientConfigFile;		//!< The json the client configs came from, empty if none.
	std::string m_ClientConfigWeapon;	//!< "weapon" and "source" of that json, for display.
	std::string m_ClientConfigSource;

	/**
	*	Reads <model file stem>.client.json: the settings the game makes in client.dll code rather than in game data,
	*	"viewModelParts" and "uvScroll". Looked for next to the model (not for a model opened from the archives), then
	*	in data/csomv/clients/. None found: no client data.
	*/
	void LoadClientConfig();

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

	const std::vector<ClientSound>& GetClientSounds() const { return m_ClientSounds; }

	/**
	*	"shotSequences": for models whose fire sequences have no muzzle event (v_mg36xmas, v_chainsawex) the game's fire
	*	event still plays the sound and ejects the shell, so the start of such a sequence (or its start over) is a shot.
	*	@return true when the current sequence just started (over) and is one of them.
	*/
	bool CheckShotSequence();

	/**
	*	@return true when the shotSequences entry CheckShotSequence just matched has "forceDrawMuzzleFlash": the viewer then draws
	*	the flash of the model's first muzzle event (see FindFirstMuzzleEvent) although the sequence has none of its own.
	*/
	bool ShotForcesMuzzleFlash() const { return m_bShotForceFlash; }

	/**
	*	Finds the first muzzle event (5001...) in the model's sequences (lowest sequence index first).
	*	@return true when there is one; iEvent and pszOptions are filled in.
	*/
	bool FindFirstMuzzleEvent( int& iEvent, const char*& pszOptions ) const;

	/**
	*	"emptySequences": the view model's "shoot empty" sequences (fire with an empty clip). The viewer plays the generic
	*	dry-fire sound when one starts (over).
	*	@return true when the current sequence just started (over) and is one of them.
	*/
	bool CheckEmptySequence();

	/**
	*	Whether a muzzle event stands for a shot (fire sounds, shell, smoke). The game plays those from the fire event,
	*	once per bullet; the viewer uses the model's muzzle events instead, minus the json's extra flashes
	*	(shotSkipEvents, by sequence index or name and event index).
	*/
	bool IsShotMuzzleEvent( const CAnimEvent& event ) const;

	const std::vector<ClientVariable>& GetClientVariables() const { return m_ClientVariables; }

	const std::vector<ClientShell>& GetClientShells() const { return m_ClientShells; }
	const std::vector<ClientSequenceEffect>& GetSequenceEffects() const { return m_SequenceEffects; }

	/**
	*	Ejects the json's shells for a muzzle event whose "when" holds for these values (the shot's, shared with the sounds).
	*	iRightHand is cl_righthand: the handlers pick the sideways direction by whether it is 0.
	*/
	void TriggerShells( int iMuzzleEvent, const std::map<std::string, ClientValue>& values, int iRightHand );

	/**
	*	Makes the json's gun smoke puffs for a muzzle event whose "when" holds for these values (the shot's), unless an
	*	entry obeys the gunsmoke cvar and it is off.
	*/
	void TriggerSmoke( int iMuzzleEvent, const std::map<std::string, ClientValue>& values );

	const std::vector<ClientSmoke>& GetClientSmokes() const { return m_ClientSmokes; }

	/**
	*	Runs the "sequenceEffects" of the current sequence when it is not the one they last ran for, as the weapons' think
	*	does with the view model's animation.
	*/
	void UpdateSequenceEffects( int iRightHand );

	/**
	*	A repeating sound to play now: the sample (empty = none), volume, pitch and engine channel.
	*/
	struct LoopSoundPlay
	{
		std::string sample;
		float flVolume = 1;
		int iPitch = 100;
		int iChannel = 0;
	};

	/**
	*	The weapon's idle sound think (client.dll sub_180F55C80), or a loopSound step's own channel / volume / pitch (a
	*	server sound repeated on a timer while a sequence runs): what to play now, if anything.
	*/
	LoopSoundPlay UpdateLoopSound( float flTime );

	/**
	*	Stops a sample the client effects started (the game's engine StopSound). The viewer entity plays and stops sounds.
	*/
	virtual void StopClientSample( const std::string& sample, int iChannel ) {}

	/**
	*	Plays a sample for a "sound" effect step. The viewer entity plays sounds.
	*/
	virtual void PlayClientSample( const std::string& sample, float flVolume, int iPitch, int iChannel ) {}

	/**
	*	Picks a settable value of a variable for the next shots, -1 = automatic (by sequence, else default).
	*/
	void SetClientVariablePick( size_t uiVariable, int iPicked );

	/**
	*	Adds the built-in "weaponId" variable (first in the list) from the client json's "weaponIds" when the json declares
	*	none: one choice per id, labelled from the install's Item.csv, default the first id.
	*/
	void AddWeaponIdVariable( const std::vector<int>& weaponIds );

	/**
	*	The InGameIDs of the weapons/*.json records (hw.dll sub_180B51180) that draw this model as one of their own v, p, w
	*	or s models, lowest first; empty without weapon data.
	*/
	std::vector<int> GetWeaponDataIds() const;

	/**
	*	After the engine data: the weapon ids of this model's skin models (and of the weapon data, for a model without a
	*	client json) are added to the built-in "weaponId" variable, which is created when there is none, so picking the
	*	id of a texture skin picks its skin model. A json-declared "weaponId" is left as it is.
	*/
	void AddEngineSkinWeaponIds();

	/**
	*	The variables' values for one shot (random ones rolled now), by name.
	*/
	std::map<std::string, ClientValue> EvaluateClientVariables() const;

	/**
	*	Whether all of the sound's "when" conditions hold for these values (an unknown variable fails).
	*/
	static bool ClientSoundMatches( const ClientSound& sound, const std::map<std::string, ClientValue>& values );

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
	*	+10000 on the view model, + the json's muzzleOptionAdd; the engine call decodes it (units digit = the sprite index,
	*	file sprites/muzzleflash<index + 1>.spr, tens digit = scale / 10, hundreds digit 1 = no roll), draws a random
	*	frame at a random roll. View model styles 1-4 (thousands digit) make a moving tempent instead, e.g. music notes.
	*/
	void TriggerMuzzleFlash( int iEvent, const char* pszOptions, bool bViewModel, ShellTempEnt* pShell = nullptr );

	/**
	*	The frame of a view effect model's animation now.
	*/
	float GetShellFrame( const ShellTempEnt& shell ) const;

	/**
	*	Dispatches the animation events of the attached view models (hw.dll animates them as model entities, so their
	*	muzzle and sound events run like the weapon's): the flash comes at their own attachment.
	*/
	void DispatchShellEvents();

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
	*	A skin model from the engine data (<model file stem>.engine.json, "skinModels"): hw.dll's table of model names
	*	without a file of their own, drawn with this model and its textures renamed to <texturePrefix><texture name>
	*	(models/texture/; a texture whose renamed file is missing stays the model's).
	*/
	struct EngineSkinModel
	{
		std::string model;			//!< Game path of the skin model, e.g. "models/v_19s1usas12.mdl".
		std::string texturePrefix;	//!< e.g. "@19s1usas12_"; empty = same textures.
		std::vector<int> weaponIds;	//!< Item.csv InGameIDs using the skin model, may be empty.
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
	bool m_bBuiltInWeaponIdVariable = false;	//!< The "weaponId" variable is AddWeaponIdVariable's.

	/**
	*	Reads <model file stem>.engine.json: settings made in hw.dll code, next to the model (not for a model opened from
	*	the archives), then data/csomv/engines/. None found: no engine data.
	*/
	void LoadEngineConfig();

	void ApplyEngineSkinModel();

	std::string m_ServerConfigFile;
	std::string m_ServerConfigSource;

	/**
	*	Reads <model file stem>.server.json: what mp.dll's weapon code plays (reload, launcher and timed fire sounds), next
	*	to the model (not for a model opened from the archives), then data/csomv/servers/. Its "sequenceEffects" have the
	*	client data's format and are appended to m_SequenceEffects (source DataType::Mp), so both run as one list.
	*	Call after LoadClientConfig.
	*/
	void LoadServerConfig();

public:
	const std::string& GetServerConfigFile() const { return m_ServerConfigFile; }
	const std::string& GetServerConfigSource() const { return m_ServerConfigSource; }

	const std::vector<EngineSkinModel>& GetEngineSkinModels() const { return m_EngineSkinModels; }
	const std::vector<EngineSkinTexture>& GetEngineSkinTextures() const { return m_EngineSkinTextures; }
	const std::string& GetEngineConfigFile() const { return m_EngineConfigFile; }
	const std::string& GetEngineConfigSource() const { return m_EngineConfigSource; }

	int GetEngineSkinModel() const { return m_iEngineSkinModel; }

	/**
	*	Applies a skin model by index (-1 = none).
	*/
	void SetEngineSkinModel( int iIndex );

	/**
	*	The skin model a weapon id uses, -1 if none.
	*/
	int FindEngineSkinModel( int iWeaponId ) const;

private:
	std::vector<WeaponPaint> m_WeaponPaints;
	std::string m_WeaponPaintFile;
	std::string m_WeaponPaintFilter;	//!< What the weapon id and skin model did to the list, for the UI; empty if nothing.
	int m_iWeaponPaint = 0;		//!< Applied paint id, 0 = none.

	/**
	*	The weapon id the Misc tab's "Weapon" stands at (picked, else the default), 0 if the client data has none.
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