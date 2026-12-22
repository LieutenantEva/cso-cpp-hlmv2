#ifndef HLMV_CHLMVSTATE_H
#define HLMV_CHLMVSTATE_H

#include <vector>
#include <memory>

#include <glm/vec3.hpp>
#include <glm/mat4x4.hpp>

#include "shared/Platform.h"
#include "graphics/OpenGL.h"
#include "graphics/Constants.h"
#include "graphics/CCamera.h"

#include "entity/CHLMVStudioModelEntity.h"

/*
*	Contains all settings used by the HLMV application.
*/
namespace hlmv
{
class CHLMVState final
{
public:
	static const glm::vec3 DEFAULT_ROTATION;

	static const float DEFAULT_FOV;

	static const float DEFAULT_FP_FOV;

public:
	CHLMVState();
	~CHLMVState();

	void ResetModelData();

	void ResetToDefaults();

	void CenterView();

	void SaveView();

	void RestoreView();

	void SetOrigin( const glm::vec3& vecOrigin );

	void ClearEntity();

	CHLMVStudioModelEntity* GetEntity() { return m_pEntity; }

	void SetEntity( CHLMVStudioModelEntity* pEntity );

	bool UsingWeaponOrigin() const { return useWeaponOrigin; }

	graphics::CCamera* GetCurrentCamera() const { return pCurrentCamera; }

	float GetCurrentFOV() const { return *pCurrentFOV; }

	void SetUseWeaponOrigin( const bool bUse );

	/**
	*	Whether the first person view angles simulator applies: weapon origin view with the simulator turned on.
	*/
	bool UsingFPViewAngles() const { return useWeaponOrigin && fpViewAnglesEnabled; }

	/**
	*	Rotation of the simulated in-game view: yaw about Z, pitch about Y, roll about X, as the game builds it.
	*	Identity when the simulator does not apply.
	*/
	glm::mat4 GetFPViewRotation() const;

	/**
	*	Whether the model is drawn mirrored. Gun models are made left handed, melee weapon models (Item.csv "Category"
	*	11, see CStudioModelEntity::IsMeleeWeapon) right handed. cl_righthand as CS 1.6: -1 guns left, knife right
	*	(nothing mirrored); 0 every weapon left (melee mirrored); 1 every weapon right (guns mirrored), as CSO draws
	*	its weapons. Applies in both views.
	*/
	bool IsModelFlipped() const;

	/**
	*	cl_righthand as the game's client code reads it (some weapons pick a side or a sprite by whether it is 0).
	*/
	int GetRightHand() const;

	/**
	*	Whether faces are culled: the Backface Culling setting, ignored (off) while the model is mirrored, like hw.dll
	*	draws a flipped view model.
	*/
	bool UsingBackfaceCulling() const { return backfaceCulling && !IsModelFlipped(); }

	bool DumpModelInfo( const char* const pszFilename );

public:
	graphics::CCamera camera;

	//Do not reset this; the user inits this!
	graphics::CCamera savedCamera;

	graphics::CCamera weaponOriginCamera;

	/**
	*	Third person FOV
	*/
	float flFOV;

	/**
	*	First person FOV
	*/
	float flFPFOV;

	/**
	*	First person view angles simulator: the camera and the view model turn together like they do in game,
	*	so the model stays in place on screen while world space effects (environment maps, lighting) change.
	*/
	bool fpViewAnglesEnabled = false;

	/**
	*	Simulated in-game view angles: pitch (positive looks down), yaw, roll; in degrees.
	*/
	glm::vec3 fpViewAngles{ 0 };

private:
	bool useWeaponOrigin;

	graphics::CCamera* pCurrentCamera = &camera;

	float* pCurrentFOV = &flFOV;

public:
	bool showBackground;

	bool showTexture;

	//Texture mode shows the entity's replacement of the texture (weapon paint, hands) if it has one. Set by the CSO Textures panel.
	bool showTextureReplacement = false;

	//Index of the texture to draw onscreen in Texture mode.
	int texture;

	int iTextureXOffset;
	int iTextureYOffset;

	int iOldTextureXOffset;
	int iOldTextureYOffset;

	float textureScale;

	char backgroundTextureFile[ MAX_PATH_LENGTH ];
	char groundTextureFile[ MAX_PATH_LENGTH ];

	bool mirror;

	RenderMode renderMode;

	bool showGround;

	bool pause;

	bool playSequence;

	/**
	*	How many polygons were drawn in the last frame. Does not include things like hitboxes or attachments, only the actual model.
	*/
	unsigned int drawnPolys;

	bool wireframeOverlay;

	bool backfaceCulling;

	bool showUVMap;

	bool overlayUVMap;

	bool drawShadows;

	bool fixShadowZFighting;

	const mstudiomesh_t* pUVMesh;	//Null if all should be drawn.

	bool antiAliasUVLines;

	bool drawAxes;

	bool drawCrosshair = false;

	bool drawGuidelines = false;

	bool drawPlayerHitbox = false;

	bool modelChanged;

private:
	CHLMVStudioModelEntity* m_pEntity;

private:
	CHLMVState( const CHLMVState& ) = delete;
	CHLMVState& operator=( const CHLMVState& other ) = delete;
};
}

#endif //HLMV_CHLMVSTATE_H