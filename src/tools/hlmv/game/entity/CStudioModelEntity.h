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

public:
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
	*	weapon, so the viewer reads them from "viewModelParts" in <model file name>_client.json next to the model, or
	*	in client/ next to the viewer (the configs extracted from client.dll).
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
	*	Reads <model file name>_client.json: the settings the game makes in client.dll code rather than in game data,
	*	"viewModelParts" and "uvScroll". Looked for next to the model, then in client/ (game tree or next to the
	*	viewer).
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
	*	Reloads the client configs from the json.
	*/
	void ReloadClientConfig() { LoadClientConfig(); }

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

	/**
	*	Writes the view model parts and bodypart UV scroll as <model file name>_client.json (or the given file).
	*	@return Whether the file was written.
	*/
	bool SaveClientConfig( const std::string& fileName, std::string* pOutError = nullptr ) const;

	/**
	*	The json file name the viewer looks for first: <model file name>_client.json next to the model.
	*/
	std::string GetDefaultClientConfigFile() const;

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