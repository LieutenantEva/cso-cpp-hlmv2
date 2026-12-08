#ifndef RENDERER_STUDIOMODEL_CMODELRENDERINFO_H
#define RENDERER_STUDIOMODEL_CMODELRENDERINFO_H

#include <glm/vec3.hpp>

#include "shared/Const.h"

/**
*	@ingroup StudioModelRenderer
*
*	@{
*/

namespace studiomdl
{
class CStudioModel;
struct TextureOverride;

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
	*	iNumTextureOverrides overrides by raw texture index of pModel (weapon paint, character hands), or null.
	*	Only for the model they were made for: view model parts get none.
	*/
	const TextureOverride* pTextureOverrides = nullptr;
	int iNumTextureOverrides = 0;
};
}

/** @} */

#endif //RENDERER_STUDIOMODEL_CMODELRENDERINFO_H