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

	byte iBlender[ 2 ];

	byte iController[ 4 ];
	byte iMouth;

	/**
	*	Merge bones like the client's StudioMergeBones: a bone whose name matches a bone of the last model drawn without
	*	this flag takes that bone's transform, the others are animated from this model's own sequence.
	*	Used for view model parts, which have the main view model's origin and angles.
	*/
	bool bMergeBones = false;
};
}

/** @} */

#endif //RENDERER_STUDIOMODEL_CMODELRENDERINFO_H