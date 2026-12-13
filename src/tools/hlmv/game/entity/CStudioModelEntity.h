#ifndef GAME_CSTUDIOMODELENTITY_H
#define GAME_CSTUDIOMODELENTITY_H

#include <array>
#include <memory>
#include <string>
#include <vector>

#include "shared/studiomodel/CStudioModel.h"
#include "shared/renderer/studiomodel/CModelRenderInfo.h"

#include "game/CAnimEvent.h"
#include "game/Events.h"

#include "CBaseAnimating.h"
#include "CSOGameTables.h"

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

		float flStartTime = 0;		//!< Anim start time (record +24): set when the state or sequence changes.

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

private:
	std::vector<ViewModelPart> m_ViewModelParts;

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

private:
	std::vector<WeaponPaint> m_WeaponPaints;
	std::string m_WeaponPaintFile;
	int m_iWeaponPaint = 0;		//!< Applied paint id, 0 = none.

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