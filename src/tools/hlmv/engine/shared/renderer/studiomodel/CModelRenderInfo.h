#ifndef RENDERER_STUDIOMODEL_CMODELRENDERINFO_H
#define RENDERER_STUDIOMODEL_CMODELRENDERINFO_H

#include <glm/mat4x4.hpp>
#include <glm/vec3.hpp>

#include "shared/Const.h"

/**
*	@ingroup StudioModelRenderer
*
*	@{
*/

namespace sprite
{
struct msprite_t;
}

namespace studiomdl
{
class CStudioModel;
struct TextureOverride;

/**
*	A muzzle flash the client draws at a view model attachment: hw.dll sub_18090BC50 (the engine's muzzle flash call,
*	efx api +160) makes a tempent with sprites/muzzleflash<N>.spr, additive, a random frame, a random roll, alive for 0.01 s.
*/
struct MuzzleFlash
{
	const sprite::msprite_t* pSprite = nullptr;
	int iAttachment = 0;
	float flScale = 0.5f;	//!< Sprite scale: the option's tens digit / 10 (0 = 0.5).
	int iFrame = 0;
	float flRoll = 0;		//!< Degrees.
};

/**
*	A sprite tempent the engine's muzzle flash call makes for a view model option with a style (thousands digit 1-4,
*	hw.dll sub_18090BC50), e.g. the guitar's music notes: unlike the plain flash it stays where it was spawned, moves
*	on its own (client.dll HUD_TempEntUpdate runs the style's callback) and lives up to a second.
*	The renderer places it at its attachment the first time the model is drawn; the entity moves, animates and removes it.
*	The '#' effect events (hw.dll R_MuzzleFlash2, game/EffectEvents.h) make the same kind of tempent, with their own
*	animation, render mode and attachment following.
*/
struct SpriteTempEnt
{
	const sprite::msprite_t* pSprite = nullptr;
	int iAttachment = 0;
	float flScale = 0.5f;
	float flFrame = 0;
	float flRoll = 0;			//!< Degrees.

	bool bAnimate = true;		//!< FTENT_SPRANIMATE: flFrame advances at flFrameRate.
	bool bLoop = true;			//!< FTENT_SPRANIMATELOOP: past the last frame keep the fraction, else die there.
	bool bAlpha = false;		//!< Render mode 4 (kRenderTransAlpha) instead of 5 (additive).
	bool bOnTop = false;		//!< Drawn over the model (AppendTopTEntity): no depth test.
	int iFollowAttachment = -1;	//!< Drawn at this attachment every frame (curstate.body - 1), -1 = stays put.
	int iEndAttachment = -1;	//!< >= 0: drawn between iFollowAttachment (flPath 0) and this one (flPath 1), both followed.
	float flPath = 0;			//!< 0 to 1 along the way from iFollowAttachment to iEndAttachment (set by the entity).

	bool bPlaced = false;		//!< Whether vecOrigin / vecBase are set (by the renderer, at the attachment).
	glm::vec3 vecOrigin{ 0 };	//!< In the model's draw space.
	glm::vec3 vecBase{ 0 };		//!< Spawn origin: the center of the circling styles (tempent x / y).

	int iStyle = 0;				//!< 1-4, 0 for the effect events.
	float flDie = 0;			//!< Removed at this time (no fade: the tempent's baseline renderamt is 0).
	float flFrameRate = 0;
	float flRadius = 0;			//!< Styles 1 and 4: circles around vecBase at flSpin rad/s.
	float flSpin = 0;
	float flPhase = 0;
	float flRise = 0;			//!< Units per second up.
	float flAmount = 1.0f;		//!< Render amount / 255 (the attach effects use 250).
	bool bAttachEffect = false;	//!< Made by an attach effect (ISharedDataMgr +1680, hw.dll sub_180910070): removed by its remove commands.
	bool bPersistent = false;	//!< Attach effect flag 0x10: kept by the removes that new attach effects and command 2 make.

	//Gun smoke puffs (client.dll sub_180ED95A0, CS 1.6 EV_HLDM_CreateSmoke): they move and tint, see SmokeThink.
	glm::vec3 vecVelocity{ 0 };	//!< Units per second in the model's draw space (the tempent's baseline.origin).
	glm::vec3 vecPlaceOffset{ 0 };	//!< Added to the attachment's origin when the tempent is placed (draw space).
	glm::vec3 vecColor{ 1.0f };	//!< Render color / 255.
	int iSmokeThink = 0;		//!< 0 none, 1 drift (sub_180EE1680), 2 drift + wind (sub_180EE1770), 3 grow and fade (sub_180EE1A60).
	float flScaleMax = 0;		//!< SmokeThink 3: the scale grows up to this.
	float flGrow = 0;			//!< Scale units added per second (hw.dll sub_1809108E0).
	float flAlphaLife = 0;		//!< > 0: the render amount is min( 100, remaining * 100 / ( flAlphaLife / 2 ) ) / 255 (sub_1809108E0).
	bool bFadeSlow = false;		//!< renderfx 5 (kRenderFxFadeSlow): the render amount drops 1/255 each engine frame.
};

/**
*	One particle of the spark shower of event 5002 (client.dll efx +272 = hw.dll sub_18090CFF0 -> sub_1809A1940, which
*	spawns "count" particles of palette colour 5 at the attachment, each with a random velocity). Placed by the renderer
*	at the attachment the first time the model is drawn, moved and removed by the entity.
*/
struct SparkParticle
{
	int iAttachment = 0;
	bool bPlaced = false;
	glm::vec3 vecOrigin{ 0 };	//!< In the model's draw space.
	glm::vec3 vecVelocity{ 0 };	//!< Units per second.
	float flDie = 0;
};

/**
*	UV scroll speed of one bodypart, as the client sets it for the view model: ISharedDataMgr vfunc +2088
*	(hw.dll sub_180B670B0, 15 bodyparts) and before each bodypart is drawn engine_studio_api SetUVScroll(u, v).
*	Units of 1/255 texture per second: the offset is frac(realtime) * speed / 255.
*/
struct BodyPartUVScroll
{
	int iU = 0;
	int iV = 0;
};

/**
*	Bodyparts the game keeps a scroll speed for (hw.dll SharedDataMgr table at +9072, index 0-14).
*/
constexpr int MAX_UVSCROLL_BODYPARTS = 15;

/**
*	Colour multiplier of one bodypart ("bodypartTint" of the client json, e.g. the m134hero's heated barrels); 1,1,1 = none.
*/
struct BodyPartTint
{
	float r = 1.0f;
	float g = 1.0f;
	float b = 1.0f;
};

/**
*	CSO only: which sequences read their animation values with STUDIO_FIXED_*_SCALE instead of the bone's scales.
*	The values are in the order of the Sequences tab's list.
*/
enum class StudioAnimScaleMode
{
	Default,	//!< None: the bone's scales, as in GoldSrc.
	Player,		//!< From STUDIO_FIXED_SCALE_SEQUENCE on.
	Shop		//!< From STUDIO_FIXED_SCALE_SEQUENCE_SHOP on.
};

/**
*	Data structure used to pass model render info into the engine.
*	TODO: this should only explicitly declare variables for studiomodel specific settings. Common settings should be accessed through a shared interface.
*/
struct CModelRenderInfo
{
	glm::vec3 vecOrigin;
	glm::vec3 vecAngles;
	glm::vec3 vecScale;

	CStudioModel* pModel;

	float flTransparency;

	int iSequence;
	float flFrame;
	int iBodygroup;
	int iSkin;

	StudioAnimScaleMode animScaleMode = StudioAnimScaleMode::Default;

	byte iBlender[ 2 ];

	byte iController[ 4 ];
	byte iMouth;

	/**
	*	Merge bones like the client's StudioMergeBones: a bone whose name matches a bone of the last model drawn without
	*	this flag takes that bone's transform, the others are animated from this model's own sequence.
	*	Used for view model parts, which have the main view model's origin and angles.
	*/
	bool bMergeBones = false;

	/**
	*	MAX_UVSCROLL_BODYPARTS scroll speeds by bodypart index, or null. Every mesh of a scrolled bodypart scrolls
	*	except chrome ones (StudioDrawPoints_gpumesh 0x1809ACBF0). View model parts share the main model's table,
	*	since the client draws them with the view entity.
	*/
	const BodyPartUVScroll* pBodyPartUVScroll = nullptr;

	/**
	*	MAX_UVSCROLL_BODYPARTS colour multipliers by bodypart index, or null.
	*/
	const BodyPartTint* pBodyPartTint = nullptr;

	/**
	*	iNumTextureOverrides overrides by raw texture index of pModel (weapon paint, character hands), or null.
	*	Only for the model they were made for: view model parts get none.
	*/
	const TextureOverride* pTextureOverrides = nullptr;
	int iNumTextureOverrides = 0;

	/**
	*	A muzzle flash to draw at an attachment of this model (after its meshes), or null.
	*/
	const MuzzleFlash* pMuzzleFlash = nullptr;

	/**
	*	iNumSpriteTempEnts muzzle tempents to draw after the meshes, or null. The renderer places the ones not placed yet.
	*/
	SpriteTempEnt* pSpriteTempEnts = nullptr;
	int iNumSpriteTempEnts = 0;

	/**
	*	Spark shower particles (event 5002) to draw as points; the renderer places the ones not placed yet.
	*/
	SparkParticle* pSparks = nullptr;
	int iNumSparks = 0;

	/**
	*	Filled with the origins of the model's first iMaxAttachmentOrigins attachments as drawn (the model's own space, before
	*	its origin, angles and scale), and iNumAttachmentOrigins set, or null. The shells start at an attachment.
	*/
	glm::vec3* pAttachmentOrigins = nullptr;
	int iMaxAttachmentOrigins = 0;
	int* piNumAttachmentOrigins = nullptr;

	/**
	*	Applied after the origin, angles and scale, or null: a model placed in another model's space (the shells).
	*/
	const glm::mat4* pLocalTransform = nullptr;
};
}

/** @} */

#endif //RENDERER_STUDIOMODEL_CMODELRENDERINFO_H