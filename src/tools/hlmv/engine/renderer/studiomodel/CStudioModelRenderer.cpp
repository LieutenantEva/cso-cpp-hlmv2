#include <glm/gtc/type_ptr.hpp>
#include <glm/mat3x3.hpp>
#include <glm/matrix.hpp>

#include <algorithm>
#include <cmath>
#include <cstring>

#include "shared/CWorldTime.h"
#include "shared/Logging.h"

#include "cvar/CCVar.h"
#include "cvar/CVarUtils.h"

#include "graphics/GraphicsUtils.h"

#include "shared/studiomodel/CStudioModel.h"
#include "shared/renderer/studiomodel/IStudioModelRendererListener.h"

#include "engine/shared/sprite/sprite.h"

#include "CStudioModelRenderer.h"
#include "shared/studiomodel/StudioV2026.h"

//Double to float conversion
#pragma warning( disable: 4244 )

cvar::CCVar g_ShowBones( "r_showbones", cvar::CCVarArgsBuilder().FloatValue( 0 ).HelpInfo( "If non-zero, shows model bones" ) );
cvar::CCVar g_ShowAttachments( "r_showattachments", cvar::CCVarArgsBuilder().FloatValue( 0 ).HelpInfo( "If non-zero, shows model attachments" ) );
cvar::CCVar g_ShowEyePosition( "r_showeyeposition", cvar::CCVarArgsBuilder().FloatValue( 0 ).HelpInfo( "If non-zero, shows model eye position" ) );
cvar::CCVar g_ShowHitboxes( "r_showhitboxes", cvar::CCVarArgsBuilder().FloatValue( 0 ).HelpInfo( "If non-zero, shows model hitboxes" ) );
cvar::CCVar g_ShowStudioNormals( "r_showstudionormals", cvar::CCVarArgsBuilder().FloatValue( 0 ).HelpInfo( "If non-zero, shows studio normals" ) );

//TODO: this is temporary until lighting can be moved somewhere else

DEFINE_COLOR_CVAR( , r_lighting, 255, 255, 255, "Lighting", cvar::CCVarArgsBuilder().Flags( cvar::Flag::ARCHIVE ).Callback( cvar::ColorCVarChanged ) );
DEFINE_COLOR_CVAR( , r_wireframecolor, 255, 0, 0, "Wireframe overlay color", cvar::CCVarArgsBuilder().Flags( cvar::Flag::ARCHIVE ).Callback( cvar::ColorCVarChanged ) );

namespace studiomdl
{
namespace
{
struct MeshMaterialState
{
	GLuint textureId = 0;
	TextureNameBlend blend = TextureNameBlend::None;
	bool bDepthWrite = true;
	bool bForceNoCull = false;	//!< "$" name with b1 bit 0 clear, or common.json CullMode Off: drawn two-sided.
	GLenum cullFace = 0;		//!< common.json CullMode Front/Back: face to cull, 0 = keep the current one.
	bool bNoAlphaTest = false;	//!< common.json BlendMode Opaque.
	bool bUnlit = false;		//!< Drawn without model lighting: "$" names (fullbright) and blended meshes.
	GLuint envCubeTexture = 0;	//!< Environment map ("$xx@NNN" names), 0 = none.
	float uOffset = 0.0f;
	float vOffset = 0.0f;
	float modR = 1.0f;
	float modG = 1.0f;
	float modB = 1.0f;
	float modA = 1.0f;
};

//Sprite bindings and UV scroll entries in the model's JSON can mark a texture additive.
void SetAdditiveFromConfig(MeshMaterialState& state)
{
	state.blend = TextureNameBlend::AdditiveAlpha;
	state.bDepthWrite = false;
	state.bUnlit = true;
}

/**
*	The entity's override of a texture (weapon paint, character hands), or null.
*/
const TextureOverride* GetTextureOverride(const CModelRenderInfo& info, const int rawTexIndex)
{
	if (!info.pTextureOverrides || rawTexIndex < 0 || rawTexIndex >= info.iNumTextureOverrides)
		return nullptr;

	return &info.pTextureOverrides[rawTexIndex];
}

MeshMaterialState ResolveMeshMaterialState(
	const CStudioModel* pModel,
	const int rawTexIndex,
	const mstudiotexture_t& texture,
	const int iSequence,
	const float flFrame,
	const TextureOverride* pOverride = nullptr)
{
	MeshMaterialState state;

	//A weapon paint whose file name has a "$" state uses that state (hw.dll sub_1806FBE00 sets byte_182B01304/5 from the
	//paint name, and the mesh draw prefers them to the model texture's).
	const TextureNameState nameState = pOverride && pOverride->bNameState
		? pOverride->nameState
		: CStudioModelConfig::DecodeTextureName(texture.name);

	if (nameState.bPrefixed)
	{
		//The engine takes the whole state from the name and ignores STUDIO_NF_ADDITIVE for these textures.
		state.blend = nameState.blend;
		state.bDepthWrite = nameState.bDepthWrite;
		state.bForceNoCull = !nameState.bCull;
		//Fullbright: StudioDrawPoints_gpumesh (0x1809ACBF0) passes 1 as the second argument of the mesh setup
		//sub_180C0A0B0 for every "$" name, which forces CSO_FULL_DLIGHT | CSO_FINAL_WHITE (render flags 0x22): the
		//vertex colour is the render colour, no shading. This includes the "$20@NNN" environment-map textures.
		//Only dword_182B012F4 (0 unless the client sets it) turns it off.
		state.bUnlit = true;
	}
	else if (texture.flags & STUDIO_NF_ADDITIVE)
	{
		state.blend = TextureNameBlend::AdditiveAlpha;
		state.bDepthWrite = false;
		state.bUnlit = true;
	}

	if (!pModel)
		return state;

	const auto& config = pModel->GetConfig();

	//Chrome meshes keep their own texture coordinates and get no environment map.
	if (!(texture.flags & STUDIO_NF_CHROME))
	{
		//A paint's "@NN" token gives the paint image its own environment map (sub_1806FB330 -> sub_180C0BE20).
		state.envCubeTexture = pOverride && pOverride->bEnvMap
			? pOverride->envCubeTexture
			: config.GetEnvMap(rawTexIndex).cubeTexture;
	}

	//common.json Materials: applied by the engine after the name state (Material::Bind runs inside the mesh draw).
	const MaterialOverride material = config.GetMaterialOverride(rawTexIndex);

	switch (material.blend)
	{
	case MaterialBlendMode::Opaque:
		state.bNoAlphaTest = true;
		state.bDepthWrite = true;
		break;

	case MaterialBlendMode::Translucent:
		//Blend char '0'/'b' becomes 'a': alpha blending, drawn in the transparent pass.
		state.blend = TextureNameBlend::Alpha;
		state.bUnlit = true;
		//The material's BaseColor (RGBA) multiplies the texture: v_bloodhunter's glass is { 1, 1, 1, 0.3 }, so the
		//blood liquid inside shows through.
		if (material.bBaseColor)
		{
			state.modR *= material.baseColor[0];
			state.modG *= material.baseColor[1];
			state.modB *= material.baseColor[2];
			state.modA *= material.baseColor[3];
		}
		break;

	case MaterialBlendMode::Additive:
		//Sets the additive flag (Flag_AdditiveBlend) without changing the name's blend char, so lighting stays.
		state.blend = TextureNameBlend::Additive;
		break;

	default:
		break;
	}

	switch (material.cull)
	{
	case MaterialCullMode::Off:
		state.bForceNoCull = true;
		break;

	case MaterialCullMode::Front:
		state.bForceNoCull = false;
		state.cullFace = GL_FRONT;
		break;

	case MaterialCullMode::Back:
		state.bForceNoCull = false;
		state.cullFace = GL_BACK;
		break;

	default:
		break;
	}

	const int resolvedIndex = config.ResolveTextureIndex(rawTexIndex);
	state.textureId = pModel->GetTextureId(resolvedIndex);

	//Character hands and weapon paint bind their image instead of the skin texture (StudioSetupSkin sub_1809A3D70).
	//StudioSetupSkin asks the model JSON (bindSpr, fadeTex, colorTex: the singleton at qword_181847560, vtable slots
	//+32/+56/+64) only when neither of them bound an image, so a replaced texture gets no sprite frame and no colour.
	const bool bReplaced = pOverride && pOverride->textureId != 0;

	if (bReplaced)
		state.textureId = pOverride->textureId;

	const float currentTime = static_cast<float>(WorldTime.GetCurrentTime());

	//bindSpr: the sprite frame replaces the image only; blend and material stay those of the skin texture.
	const GLuint sprTexId = bReplaced ? 0 : config.GetBoundSpriteTextureId(rawTexIndex, iSequence, flFrame, currentTime);
	if (sprTexId != 0)
		state.textureId = sprTexId;

	const TextureUVConfig uvCfg = pModel->GetTextureUVConfig(rawTexIndex);
	float uSpeed = uvCfg.flUScrollSpeed;
	float vSpeed = uvCfg.flVScrollSpeed;
	bool uvAdditive = false;

	if (config.GetUVScroll(rawTexIndex, texture.name, iSequence, uSpeed, vSpeed, uvAdditive))
	{
		// Override with per-texture UI values if user modified them, or keep JSON sequence speed
		if (uvCfg.flUScrollSpeed != 0.0f || uvCfg.flVScrollSpeed != 0.0f)
		{
			uSpeed = uvCfg.flUScrollSpeed;
			vSpeed = uvCfg.flVScrollSpeed;
		}
		if (uvAdditive)
			SetAdditiveFromConfig(state);
	}

	//UV scroll as hw.dll applies the studio API's SetUVScroll(u, v) (engine_studio_api slot 52, sub_1809A83A0):
	//StudioDrawPoints_gpumesh adds frac(realtime) * speed to the texture coordinates (texOffset.xy of mdlrender.vs),
	//speed = value / 255. The offset restarts every second, so only whole speeds scroll without a jump.
	const float timeFraction = currentTime - std::floor(currentTime);

	if (uSpeed != 0.0f)
		state.uOffset = timeFraction * uSpeed;
	if (vSpeed != 0.0f)
		state.vOffset = timeFraction * vSpeed;

	if (!bReplaced)
		config.GetColorModulation(rawTexIndex, iSequence, currentTime, state.modR, state.modG, state.modB, state.modA);

	return state;
}

/**
*	The client's per-bodypart UV scroll (CModelRenderInfo::pBodyPartUVScroll, from <model>.client.json).
*	client.dll sub_1814EEF60 runs before each bodypart is drawn: SetUVScroll(0, 0), then for the view model
*	SetUVScroll(table[bodypart]) (ISharedDataMgr vfunc +2096). StudioDrawPoints_gpumesh then gives every mesh of that
*	bodypart the offset frac(realtime) * speed / 255, except meshes whose texture flags have bit 2 (chrome).
*	A texture with a scroll of its own in the viewer (model JSON uvScroll, Textures panel) keeps that one.
*/
void ApplyBodyPartUVScroll(MeshMaterialState& state, const CModelRenderInfo& info, const int iBodyPart, const int textureFlags)
{
	if (!info.pBodyPartUVScroll || iBodyPart < 0 || iBodyPart >= MAX_UVSCROLL_BODYPARTS || (textureFlags & STUDIO_NF_CHROME))
		return;

	if (state.uOffset != 0.0f || state.vOffset != 0.0f)
		return;

	const BodyPartUVScroll& scroll = info.pBodyPartUVScroll[iBodyPart];

	if (scroll.iU == 0 && scroll.iV == 0)
		return;

	const double flTime = WorldTime.GetCurrentTime();
	const float flFraction = static_cast<float>(flTime - std::floor(flTime));

	state.uOffset = static_cast<float>(scroll.iU) / 255.0f * flFraction;
	state.vOffset = static_cast<float>(scroll.iV) / 255.0f * flFraction;
}

/**
*	The client's per-bodypart colour multiplier (CModelRenderInfo::pBodyPartTint, "bodypartTint" of the client json).
*/
void ApplyBodyPartTint(MeshMaterialState& state, const CModelRenderInfo& info, const int iBodyPart)
{
	if (!info.pBodyPartTint || iBodyPart < 0 || iBodyPart >= MAX_UVSCROLL_BODYPARTS)
		return;

	const BodyPartTint& tint = info.pBodyPartTint[iBodyPart];
	state.modR *= tint.r;
	state.modG *= tint.g;
	state.modB *= tint.b;
}

/**
*	Sort key for a texture: blended "$" names are drawn after opaque meshes, like STUDIO_NF_ADDITIVE ones
*	(the engine's transparent-pass split).
*/
int GetMeshSortFlags(const CStudioModel* pModel, const int rawTexIndex, const mstudiotexture_t& texture, const TextureOverride* pOverride = nullptr)
{
	int flags = texture.flags;

	const TextureNameState nameState = pOverride && pOverride->bNameState
		? pOverride->nameState
		: CStudioModelConfig::DecodeTextureName(texture.name);

	if (nameState.IsBlended())
		flags |= STUDIO_NF_ADDITIVE;

	//common.json Translucent/Additive materials go to the transparent pass as well.
	if (pModel && pModel->GetConfig().GetMaterialOverride(rawTexIndex).IsTransparent())
		flags |= STUDIO_NF_ADDITIVE;

	return flags;
}

/**
*	Face culling as set up by the viewer before the model is drawn. Mesh state never turns culling on
*	when the user turned it off.
*/
struct CullState
{
	GLboolean bEnabled = GL_FALSE;
	GLint mode = GL_BACK;

	static CullState Save()
	{
		CullState state;
		state.bEnabled = glIsEnabled(GL_CULL_FACE);
		glGetIntegerv(GL_CULL_FACE_MODE, &state.mode);
		return state;
	}
};

/**
*	Sets blend, depth write and cull state for one mesh. The caller restores face culling with RestoreMeshState.
*/
void ApplyMeshState(const MeshMaterialState& state, const float alpha, const CullState& cull)
{
	glDepthMask(state.bDepthWrite ? GL_TRUE : GL_FALSE);

	switch (state.blend)
	{
	case TextureNameBlend::Alpha:
		glEnable(GL_BLEND);
		glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
		break;

	case TextureNameBlend::Additive:
		glEnable(GL_BLEND);
		glBlendFunc(GL_ONE, GL_ONE);
		break;

	case TextureNameBlend::AdditiveAlpha:
		glEnable(GL_BLEND);
		glBlendFunc(GL_SRC_ALPHA, GL_ONE);
		break;

	default:
		if (alpha < 1.0f)
		{
			glEnable(GL_BLEND);
			glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
		}
		else
			glDisable(GL_BLEND);
		break;
	}

	if (state.bForceNoCull)
		glDisable(GL_CULL_FACE);
	else if (state.cullFace != 0 && cull.bEnabled)
		glCullFace(state.cullFace);
}

void RestoreMeshState(const MeshMaterialState& state, const CullState& cull)
{
	if (state.bForceNoCull && cull.bEnabled)
		glEnable(GL_CULL_FACE);

	if (state.cullFace != 0 && cull.bEnabled)
		glCullFace(static_cast<GLenum>(cull.mode));
}

/**
*	Environment map on texture unit 1: (diffuse * vertex colour) * cube(R), the CSO_ENV path of the game's mdlrender.fs
*	(the vertex colour is white for the usual "$20@NNN" names, which are fullbright)
*	(addBright is 0 in every retail @NNN.txt, so the "+ addBright" term is left out).
*	Fixed function reflection texgen gives R in eye space; the texture matrix takes it to world space and negates Z
*	like the game's vertex shader. Each vertex needs a glNormal in the space of the current modelview.
*/
void BeginEnvMap(const GLuint cubeTexture, const glm::mat4& textureMatrix)
{
	glActiveTexture(GL_TEXTURE1);

	glBindTexture(GL_TEXTURE_CUBE_MAP, cubeTexture);
	glEnable(GL_TEXTURE_CUBE_MAP);
	glTexEnvi(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_MODULATE);

	glTexGeni(GL_S, GL_TEXTURE_GEN_MODE, GL_REFLECTION_MAP);
	glTexGeni(GL_T, GL_TEXTURE_GEN_MODE, GL_REFLECTION_MAP);
	glTexGeni(GL_R, GL_TEXTURE_GEN_MODE, GL_REFLECTION_MAP);
	glEnable(GL_TEXTURE_GEN_S);
	glEnable(GL_TEXTURE_GEN_T);
	glEnable(GL_TEXTURE_GEN_R);

	glMatrixMode(GL_TEXTURE);
	glLoadMatrixf(glm::value_ptr(textureMatrix));
	glMatrixMode(GL_MODELVIEW);

	glActiveTexture(GL_TEXTURE0);

	//The model may be scaled; reflection needs unit normals.
	glEnable(GL_NORMALIZE);
}

void EndEnvMap()
{
	glDisable(GL_NORMALIZE);

	glActiveTexture(GL_TEXTURE1);

	glMatrixMode(GL_TEXTURE);
	glLoadIdentity();
	glMatrixMode(GL_MODELVIEW);

	glDisable(GL_TEXTURE_GEN_S);
	glDisable(GL_TEXTURE_GEN_T);
	glDisable(GL_TEXTURE_GEN_R);
	glDisable(GL_TEXTURE_CUBE_MAP);
	glBindTexture(GL_TEXTURE_CUBE_MAP, 0);

	glActiveTexture(GL_TEXTURE0);
}

/**
*	Vertex colour for a mesh. (ONE, ONE) ignores alpha, so the colour is scaled by it instead to keep the viewer's
*	transparency setting working.
*/
void SetMeshVertexColor(const MeshMaterialState& state, const glm::vec3& light, const float alpha)
{
	glm::vec3 color{ state.modR, state.modG, state.modB };

	if (!state.bUnlit)
		color *= light;

	if (state.blend == TextureNameBlend::Additive)
		color *= alpha;

	glColor4f(color.r, color.g, color.b, alpha);
}
} // namespace

CStudioModelRenderer::CStudioModelRenderer()
{
}

CStudioModelRenderer::~CStudioModelRenderer()
{
}

bool CStudioModelRenderer::Initialize()
{
	m_uiModelsDrawnCount = 0;

	m_uiDrawnPolygonsCount = 0;

	return true;
}

void CStudioModelRenderer::Shutdown()
{
}

void CStudioModelRenderer::RunFrame()
{
}

unsigned int CStudioModelRenderer::DrawModel( studiomdl::CModelRenderInfo* const pRenderInfo, const renderer::DrawFlags_t flags )
{
	if( !pRenderInfo )
	{
		Error( "CStudioModelRenderer::DrawModel: Called with null render info!\n" );
		return 0;
	}

	m_pRenderInfo = pRenderInfo;

	if( pRenderInfo->pModel )
	{
		m_pStudioHdr = pRenderInfo->pModel->GetStudioHeader();
		m_pTextureHdr = pRenderInfo->pModel->GetTextureHeader();
	}
	else
	{
		Error( "CStudioModelRenderer::DrawModel: Called with null model!\n" );
		return 0;
	}

	++m_uiModelsDrawnCount; // render data cache cookie

	m_pxformverts = &m_xformverts[ 0 ];
	m_pvlightvalues = &m_lightvalues[ 0 ];

	if( m_pStudioHdr->numbodyparts == 0 )
		return 0;

	//The modelview holds only the camera here: its inverse rotation takes eye space directions to world space.
	{
		GLfloat view[ 16 ];
		glGetFloatv( GL_MODELVIEW_MATRIX, view );

		const glm::mat3 worldFromEye = glm::inverse( glm::mat3( glm::make_mat4( view ) ) );
		const glm::mat3 flipZ( 1, 0, 0, 0, 1, 0, 0, 0, -1 );

		m_envTextureMatrix = glm::mat4( flipZ * worldFromEye );
	}

	glPushMatrix();

	auto origin = m_pRenderInfo->vecOrigin;

	//The game applies a 1 unit offset to make view models look nicer
	//See https://github.com/ValveSoftware/halflife/blob/c76dd531a79a176eef7cdbca5a80811123afbbe2/cl_dll/view.cpp#L665-L668
	if( flags & renderer::DrawFlag::IS_VIEW_MODEL )
	{
		origin.z -= 1;
	}

	glTranslatef( origin[ 0 ], origin[ 1 ], origin[ 2 ] );

	glRotatef( m_pRenderInfo->vecAngles[ 1 ], 0, 0, 1 );
	glRotatef( m_pRenderInfo->vecAngles[ 0 ], 0, 1, 0 );
	glRotatef( m_pRenderInfo->vecAngles[ 2 ], 1, 0, 0 );

	glScalef( m_pRenderInfo->vecScale.x, m_pRenderInfo->vecScale.y, m_pRenderInfo->vecScale.z );

	if( m_pRenderInfo->pLocalTransform )
		glMultMatrixf( glm::value_ptr( *m_pRenderInfo->pLocalTransform ) );

	SetUpBones();

	//Where the attachments are this frame, for what starts there later (the shells).
	if( m_pRenderInfo->pAttachmentOrigins && m_pRenderInfo->piNumAttachmentOrigins )
	{
		const int iCount = std::min( m_pStudioHdr->numattachments, m_pRenderInfo->iMaxAttachmentOrigins );

		for( int i = 0; i < iCount; ++i )
		{
			const mstudioattachment_t& attachment = m_pStudioHdr->GetAttachments()[ i ];
			VectorTransform( attachment.org, m_bonetransform[ attachment.bone ], m_pRenderInfo->pAttachmentOrigins[ i ] );
		}

		*m_pRenderInfo->piNumAttachmentOrigins = iCount;
	}

	SetupLighting();

	unsigned int uiDrawnPolys = 0;

	if( m_pListener )
		m_pListener->OnPreDraw( *this, *m_pRenderInfo );

	const bool fixShadowZFighting = (flags & renderer::DrawFlag::FIX_SHADOW_Z_FIGHTING) != 0;

	if( !( flags & renderer::DrawFlag::NODRAW ) && m_pRenderInfo->flTransparency > 0.0f )
	{
		//Solid meshes of all bodyparts first, then the blended ones, as hw.dll's transparent pass split does.
		m_MeshPass = MeshPass::Solid;

		for( int i = 0; i < m_pStudioHdr->numbodyparts; i++ )
		{
			SetupModel( i );
			uiDrawnPolys += DrawPoints(false);

			if (flags & renderer::DrawFlag::DRAW_SHADOWS)
			{
				uiDrawnPolys += DrawShadows(fixShadowZFighting, false);
			}
		}

		m_MeshPass = MeshPass::Transparent;

		for( int i = 0; i < m_pStudioHdr->numbodyparts; i++ )
		{
			SetupModel( i );
			uiDrawnPolys += DrawPoints(false);
		}

		m_MeshPass = MeshPass::All;

		if( m_pRenderInfo->pMuzzleFlash )
			DrawMuzzleFlash( *m_pRenderInfo->pMuzzleFlash );

		if( m_pRenderInfo->pSpriteTempEnts )
			DrawSpriteTempEnts( m_pRenderInfo->pSpriteTempEnts, m_pRenderInfo->iNumSpriteTempEnts );

		if( m_pRenderInfo->pSparks )
			DrawSparks( m_pRenderInfo->pSparks, m_pRenderInfo->iNumSparks );
	}

	//The overlays below turn off texturing, depth testing and so on. Restore the caller's state afterwards:
	//view model parts are drawn right after the main model.
	glPushAttrib( GL_ENABLE_BIT | GL_POLYGON_BIT | GL_COLOR_BUFFER_BIT | GL_CURRENT_BIT );

	if( flags & renderer::DrawFlag::WIREFRAME_OVERLAY )
	{
		//TODO: restore render mode after this? - Solokiller
		glPolygonMode( GL_FRONT_AND_BACK, GL_LINE );
		glDisable( GL_TEXTURE_2D );
		glDisable( GL_CULL_FACE );
		glEnable( GL_DEPTH_TEST );

		for( int i = 0; i < m_pStudioHdr->numbodyparts; i++ )
		{
			SetupModel( i );
			if (m_pRenderInfo->flTransparency > 0.0f)
			{
				uiDrawnPolys += DrawPoints(true);

				if (flags & renderer::DrawFlag::DRAW_SHADOWS)
				{
					uiDrawnPolys += DrawShadows(fixShadowZFighting, true);
				}
			}
		}
	}

	// draw bones
	if( g_ShowBones.GetBool() )
	{
		DrawBones();
	}

	if( g_ShowAttachments.GetBool() )
	{
		DrawAttachments();
	}

	if( g_ShowEyePosition.GetBool() )
	{
		DrawEyePosition();
	}

	if( g_ShowHitboxes.GetBool() )
	{
		DrawHitBoxes();
	}

	if( g_ShowStudioNormals.GetBool() )
	{
		DrawNormals();
	}

	//Call this after the above debug operations so overlaying works properly.
	if( m_pListener )
		m_pListener->OnPostDraw( *this, *m_pRenderInfo );

	glPopAttrib();

	glPopMatrix();

	m_uiDrawnPolygonsCount += uiDrawnPolys;

	return uiDrawnPolys;
}

void CStudioModelRenderer::DrawMuzzleFlash( const MuzzleFlash& flash )
{
	if( !m_pStudioHdr || !flash.pSprite || flash.pSprite->numframes <= 0 || flash.iAttachment < 0 || flash.iAttachment >= m_pStudioHdr->numattachments )
		return;

	const mstudioattachment_t& attachment = m_pStudioHdr->GetAttachments()[ flash.iAttachment ];

	glm::vec3 vecOrigin;
	VectorTransform( attachment.org, m_bonetransform[ attachment.bone ], vecOrigin );

	DrawSpriteQuad( flash.pSprite, flash.iFrame, vecOrigin, flash.flScale, flash.flRoll );
}

void CStudioModelRenderer::DrawSpriteTempEnts( SpriteTempEnt* pTempEnts, const int iCount )
{
	if( !m_pStudioHdr )
		return;

	for( int i = 0; i < iCount; ++i )
	{
		SpriteTempEnt& tempEnt = pTempEnts[ i ];

		if( !tempEnt.pSprite || tempEnt.pSprite->numframes <= 0 )
			continue;

		//The engine spawns it at the attachment's origin of the moment; it does not follow the model afterwards.
		if( !tempEnt.bPlaced )
		{
			if( tempEnt.iAttachment < 0 || tempEnt.iAttachment >= m_pStudioHdr->numattachments )
			{
				//The spawn attachment (event - 5000) / 10 may not exist (v_rocketpistol reload: 5031 = attachment 3, the model has 3):
				//a sprite that follows a valid attachment is drawn there every frame anyway, so it still spawns.
				if( tempEnt.iFollowAttachment < 0 || tempEnt.iFollowAttachment >= m_pStudioHdr->numattachments )
					continue;

				tempEnt.vecOrigin = glm::vec3( 0 );
			}
			else
			{
				const mstudioattachment_t& attachment = m_pStudioHdr->GetAttachments()[ tempEnt.iAttachment ];

				VectorTransform( attachment.org, m_bonetransform[ attachment.bone ], tempEnt.vecOrigin );
			}

			tempEnt.vecOrigin += tempEnt.vecPlaceOffset;
			tempEnt.vecBase = tempEnt.vecOrigin;
			tempEnt.bPlaced = true;
		}

		//Unless it follows an attachment (R_GetAttachmentPoint from curstate.body): then it is drawn there each frame.
		glm::vec3 vecOrigin = tempEnt.vecOrigin;

		if( tempEnt.iFollowAttachment >= 0 )
		{
			if( tempEnt.iFollowAttachment >= m_pStudioHdr->numattachments )
				continue;

			const mstudioattachment_t& attachment = m_pStudioHdr->GetAttachments()[ tempEnt.iFollowAttachment ];

			VectorTransform( attachment.org, m_bonetransform[ attachment.bone ], vecOrigin );

			//A start / end pair (the two attachments of one wing bone): the sprite travels from the first to the second.
			if( tempEnt.iEndAttachment >= 0 && tempEnt.iEndAttachment < m_pStudioHdr->numattachments )
			{
				const mstudioattachment_t& end = m_pStudioHdr->GetAttachments()[ tempEnt.iEndAttachment ];

				glm::vec3 vecEnd;
				VectorTransform( end.org, m_bonetransform[ end.bone ], vecEnd );
				vecOrigin += ( vecEnd - vecOrigin ) * std::clamp( tempEnt.flPath, 0.0f, 1.0f );
			}
		}

		DrawSpriteQuad( tempEnt.pSprite, static_cast<int>( tempEnt.flFrame ), vecOrigin, tempEnt.flScale, tempEnt.flRoll, tempEnt.bAlpha, tempEnt.bOnTop, tempEnt.flAmount,
			tempEnt.vecColor );
	}
}

void CStudioModelRenderer::DrawSparks( SparkParticle* pSparks, const int iCount )
{
	if( !m_pStudioHdr )
		return;

	for( int i = 0; i < iCount; ++i )
	{
		SparkParticle& spark = pSparks[ i ];

		if( !spark.bPlaced )
		{
			if( spark.iAttachment < 0 || spark.iAttachment >= m_pStudioHdr->numattachments )
				continue;

			const mstudioattachment_t& attachment = m_pStudioHdr->GetAttachments()[ spark.iAttachment ];

			VectorTransform( attachment.org, m_bonetransform[ attachment.bone ], spark.vecOrigin );
			spark.bPlaced = true;
		}
	}

	glPushAttrib( GL_ENABLE_BIT | GL_CURRENT_BIT | GL_POINT_BIT | GL_DEPTH_BUFFER_BIT | GL_COLOR_BUFFER_BIT );

	glDisable( GL_TEXTURE_2D );
	glDisable( GL_LIGHTING );
	glDisable( GL_CULL_FACE );
	glEnable( GL_BLEND );
	glBlendFunc( GL_SRC_ALPHA, GL_ONE );
	glDepthMask( GL_FALSE );
	glEnable( GL_POINT_SMOOTH );
	glPointSize( 3.0f );
	glColor4f( 1.0f, 0.65f, 0.2f, 1.0f );

	glBegin( GL_POINTS );

	for( int i = 0; i < iCount; ++i )
	{
		if( pSparks[ i ].bPlaced )
			glVertex3fv( glm::value_ptr( pSparks[ i ].vecOrigin ) );
	}

	glEnd();

	glPopAttrib();
}

void CStudioModelRenderer::DrawSpriteQuad( const sprite::msprite_t* pSprite, const int iFrame, const glm::vec3& vecOrigin, const float flScale, const float flRoll,
	const bool bAlpha, const bool bOnTop, const float flAmount, const glm::vec3& vecColor )
{
	const sprite::mspriteframedesc_t& framedesc = pSprite->frames[ std::clamp( iFrame, 0, pSprite->numframes - 1 ) ];

	const sprite::mspriteframe_t* pFrame = framedesc.type == sprite::spriteframetype_t::SINGLE ? framedesc.frameptr : framedesc.GetGroup()->frames[ 0 ];

	if( !pFrame )
		return;

	//The camera's right and up in the model's space, from the modelview matrix (the model's scale is divided out of the size).
	GLfloat modelview[ 16 ];
	glGetFloatv( GL_MODELVIEW_MATRIX, modelview );

	glm::vec3 vecRight( modelview[ 0 ], modelview[ 4 ], modelview[ 8 ] );
	glm::vec3 vecUp( modelview[ 1 ], modelview[ 5 ], modelview[ 9 ] );

	const float flModelScale = glm::length( vecRight );

	if( flModelScale <= 0.0f )
		return;

	vecRight /= flModelScale;
	vecUp = glm::normalize( vecUp );

	const float flRollRad = glm::radians( flRoll );
	const glm::vec3 vecRolledRight = vecRight * cosf( flRollRad ) + vecUp * sinf( flRollRad );
	const glm::vec3 vecRolledUp = vecUp * cosf( flRollRad ) - vecRight * sinf( flRollRad );

	//The quad spans the frame's extents around the origin (hw.dll R_DrawSpriteModel sub_18093E640), not always centered.
	const float flFrameScale = flScale / flModelScale;

	const glm::vec3 vecLeft = vecRolledRight * ( pFrame->left * flFrameScale );
	const glm::vec3 vecRightEdge = vecRolledRight * ( pFrame->right * flFrameScale );
	const glm::vec3 vecTop = vecRolledUp * ( pFrame->up * flFrameScale );
	const glm::vec3 vecBottom = vecRolledUp * ( pFrame->down * flFrameScale );

	glPushAttrib( GL_ENABLE_BIT | GL_COLOR_BUFFER_BIT | GL_CURRENT_BIT | GL_DEPTH_BUFFER_BIT | GL_TEXTURE_BIT );

	//Render mode 5 (additive), full amount, white (hw.dll sub_180911060); 4 (alpha blend) for the effect events' D.
	glEnable( GL_TEXTURE_2D );
	glBindTexture( GL_TEXTURE_2D, pFrame->gl_texturenum );
	glTexEnvi( GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_MODULATE );
	glEnable( GL_BLEND );
	glBlendFunc( GL_SRC_ALPHA, bAlpha ? GL_ONE_MINUS_SRC_ALPHA : GL_ONE );

	if( bOnTop )
		glDisable( GL_DEPTH_TEST );
	glDisable( GL_ALPHA_TEST );
	glDisable( GL_CULL_FACE );
	glDisable( GL_LIGHTING );
	glDepthMask( GL_FALSE );
	//The tempent's render color (white unless set, e.g. the gun smoke's grey).
	glColor4f( vecColor.r, vecColor.g, vecColor.b, flAmount );

	glBegin( GL_TRIANGLE_STRIP );

	glTexCoord2f( 0, 0 );
	glVertex3fv( glm::value_ptr( vecOrigin + vecLeft + vecTop ) );

	glTexCoord2f( 1, 0 );
	glVertex3fv( glm::value_ptr( vecOrigin + vecRightEdge + vecTop ) );

	glTexCoord2f( 0, 1 );
	glVertex3fv( glm::value_ptr( vecOrigin + vecLeft + vecBottom ) );

	glTexCoord2f( 1, 1 );
	glVertex3fv( glm::value_ptr( vecOrigin + vecRightEdge + vecBottom ) );

	glEnd();

	glPopAttrib();
}

void CStudioModelRenderer::DrawSingleBone( const int iBone )
{
	if( !m_pStudioHdr || iBone < 0 || iBone >= m_pStudioHdr->numbones )
		return;

	const mstudiobone_t* const pbones = m_pStudioHdr->GetBones();
	glDisable( GL_TEXTURE_2D );
	glDisable( GL_DEPTH_TEST );

	if( pbones[ iBone ].parent >= 0 )
	{
		glPointSize( 10.0f );
		glColor3f( 0, 0.7f, 1 );
		glBegin( GL_LINES );
		glVertex3f( m_bonetransform[ pbones[ iBone ].parent ][ 0 ][ 3 ], m_bonetransform[ pbones[ iBone ].parent ][ 1 ][ 3 ], m_bonetransform[ pbones[ iBone ].parent ][ 2 ][ 3 ] );
		glVertex3f( m_bonetransform[ iBone ][ 0 ][ 3 ], m_bonetransform[ iBone ][ 1 ][ 3 ], m_bonetransform[ iBone ][ 2 ][ 3 ] );
		glEnd();

		glColor3f( 0, 0, 0.8f );
		glBegin( GL_POINTS );
		if( pbones[ pbones[ iBone ].parent ].parent != -1 )
			glVertex3f( m_bonetransform[ pbones[ iBone ].parent ][ 0 ][ 3 ], m_bonetransform[ pbones[ iBone ].parent ][ 1 ][ 3 ], m_bonetransform[ pbones[ iBone ].parent ][ 2 ][ 3 ] );
		glVertex3f( m_bonetransform[ iBone ][ 0 ][ 3 ], m_bonetransform[ iBone ][ 1 ][ 3 ], m_bonetransform[ iBone ][ 2 ][ 3 ] );
		glEnd();
	}
	else
	{
		// draw parent bone node
		glPointSize( 10.0f );
		glColor3f( 0.8f, 0, 0 );
		glBegin( GL_POINTS );
		glVertex3f( m_bonetransform[ iBone ][ 0 ][ 3 ], m_bonetransform[ iBone ][ 1 ][ 3 ], m_bonetransform[ iBone ][ 2 ][ 3 ] );
		glEnd();
	}

	glPointSize( 1.0f );
}

void CStudioModelRenderer::DrawSingleAttachment( const int iAttachment )
{
	if( !m_pStudioHdr || iAttachment < 0 || iAttachment >= m_pStudioHdr->numattachments )
		return;

	glDisable( GL_TEXTURE_2D );
	glDisable( GL_CULL_FACE );
	glDisable( GL_DEPTH_TEST );

	mstudioattachment_t *pattachments = m_pStudioHdr->GetAttachments();
	glm::vec3 v[ 4 ];
	VectorTransform( pattachments[ iAttachment ].org, m_bonetransform[ pattachments[ iAttachment ].bone ], v[ 0 ] );
	VectorTransform( pattachments[ iAttachment ].vectors[ 0 ], m_bonetransform[ pattachments[ iAttachment ].bone ], v[ 1 ] );
	VectorTransform( pattachments[ iAttachment ].vectors[ 1 ], m_bonetransform[ pattachments[ iAttachment ].bone ], v[ 2 ] );
	VectorTransform( pattachments[ iAttachment ].vectors[ 2 ], m_bonetransform[ pattachments[ iAttachment ].bone ], v[ 3 ] );
	glBegin( GL_LINES );
	glColor3f( 0, 1, 1 );
	glVertex3fv( glm::value_ptr( v[ 0 ] ) );
	glColor3f( 1, 1, 1 );
	glVertex3fv( glm::value_ptr( v[ 1 ] ) );
	glColor3f( 0, 1, 1 );
	glVertex3fv( glm::value_ptr( v[ 0 ] ) );
	glColor3f( 1, 1, 1 );
	glVertex3fv( glm::value_ptr( v[ 2 ] ) );
	glColor3f( 0, 1, 1 );
	glVertex3fv( glm::value_ptr( v[ 0 ] ) );
	glColor3f( 1, 1, 1 );
	glVertex3fv( glm::value_ptr( v[ 3 ] ) );
	glEnd();

	glPointSize( 10 );
	glColor3f( 0, 1, 0 );
	glBegin( GL_POINTS );
	glVertex3fv( glm::value_ptr( v[ 0 ] ) );
	glEnd();
	glPointSize( 1 );
}

void CStudioModelRenderer::DrawSingleHitbox(const int hitboxIndex)
{
	if (!m_pStudioHdr || hitboxIndex < 0 || hitboxIndex >= m_pStudioHdr->numhitboxes)
		return;

	glDisable(GL_TEXTURE_2D);
	glDisable(GL_CULL_FACE);
	if (m_pRenderInfo->flTransparency < 1.0f)
		glDisable(GL_DEPTH_TEST);
	else
		glEnable(GL_DEPTH_TEST);

	glColor4f(1, 0, 0, 0.5f);

	glPolygonMode(GL_FRONT_AND_BACK, GL_LINE);
	glEnable(GL_BLEND);
	glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);

	mstudiobbox_t* hitbox = m_pStudioHdr->GetHitBox(hitboxIndex);
	glm::vec3 v[8], v2[8];

	glm::vec3 bbmin = hitbox->bbmin;
	glm::vec3 bbmax = hitbox->bbmax;

	v[0][0] = bbmin[0];
	v[0][1] = bbmax[1];
	v[0][2] = bbmin[2];

	v[1][0] = bbmin[0];
	v[1][1] = bbmin[1];
	v[1][2] = bbmin[2];

	v[2][0] = bbmax[0];
	v[2][1] = bbmax[1];
	v[2][2] = bbmin[2];

	v[3][0] = bbmax[0];
	v[3][1] = bbmin[1];
	v[3][2] = bbmin[2];

	v[4][0] = bbmax[0];
	v[4][1] = bbmax[1];
	v[4][2] = bbmax[2];

	v[5][0] = bbmax[0];
	v[5][1] = bbmin[1];
	v[5][2] = bbmax[2];

	v[6][0] = bbmin[0];
	v[6][1] = bbmax[1];
	v[6][2] = bbmax[2];

	v[7][0] = bbmin[0];
	v[7][1] = bbmin[1];
	v[7][2] = bbmax[2];

	VectorTransform(v[0], m_bonetransform[hitbox->bone], v2[0]);
	VectorTransform(v[1], m_bonetransform[hitbox->bone], v2[1]);
	VectorTransform(v[2], m_bonetransform[hitbox->bone], v2[2]);
	VectorTransform(v[3], m_bonetransform[hitbox->bone], v2[3]);
	VectorTransform(v[4], m_bonetransform[hitbox->bone], v2[4]);
	VectorTransform(v[5], m_bonetransform[hitbox->bone], v2[5]);
	VectorTransform(v[6], m_bonetransform[hitbox->bone], v2[6]);
	VectorTransform(v[7], m_bonetransform[hitbox->bone], v2[7]);

	graphics::DrawBox(v2);
}

void CStudioModelRenderer::DrawBones()
{
	const mstudiobone_t* const pbones = m_pStudioHdr->GetBones();
	glDisable( GL_TEXTURE_2D );
	glDisable( GL_DEPTH_TEST );

	for( int i = 0; i < m_pStudioHdr->numbones; i++ )
	{
		if( pbones[ i ].parent >= 0 )
		{
			glPointSize( 3.0f );
			glColor3f( 1, 0.7f, 0 );
			glBegin( GL_LINES );
			glVertex3f( m_bonetransform[ pbones[ i ].parent ][ 0 ][ 3 ], m_bonetransform[ pbones[ i ].parent ][ 1 ][ 3 ], m_bonetransform[ pbones[ i ].parent ][ 2 ][ 3 ] );
			glVertex3f( m_bonetransform[ i ][ 0 ][ 3 ], m_bonetransform[ i ][ 1 ][ 3 ], m_bonetransform[ i ][ 2 ][ 3 ] );
			glEnd();

			glColor3f( 0, 0, 0.8f );
			glBegin( GL_POINTS );
			if( pbones[ pbones[ i ].parent ].parent != -1 )
				glVertex3f( m_bonetransform[ pbones[ i ].parent ][ 0 ][ 3 ], m_bonetransform[ pbones[ i ].parent ][ 1 ][ 3 ], m_bonetransform[ pbones[ i ].parent ][ 2 ][ 3 ] );
			glVertex3f( m_bonetransform[ i ][ 0 ][ 3 ], m_bonetransform[ i ][ 1 ][ 3 ], m_bonetransform[ i ][ 2 ][ 3 ] );
			glEnd();
		}
		else
		{
			// draw parent bone node
			glPointSize( 5.0f );
			glColor3f( 0.8f, 0, 0 );
			glBegin( GL_POINTS );
			glVertex3f( m_bonetransform[ i ][ 0 ][ 3 ], m_bonetransform[ i ][ 1 ][ 3 ], m_bonetransform[ i ][ 2 ][ 3 ] );
			glEnd();
		}
	}

	glPointSize( 1.0f );
}

void CStudioModelRenderer::DrawAttachments()
{
	glDisable( GL_TEXTURE_2D );
	glDisable( GL_CULL_FACE );
	glDisable( GL_DEPTH_TEST );

	for( int i = 0; i < m_pStudioHdr->numattachments; i++ )
	{
		mstudioattachment_t *pattachments = m_pStudioHdr->GetAttachments();
		glm::vec3 v[ 4 ];
		VectorTransform( pattachments[ i ].org, m_bonetransform[ pattachments[ i ].bone ], v[ 0 ] );
		VectorTransform( pattachments[ i ].vectors[ 0 ], m_bonetransform[ pattachments[ i ].bone ], v[ 1 ] );
		VectorTransform( pattachments[ i ].vectors[ 1 ], m_bonetransform[ pattachments[ i ].bone ], v[ 2 ] );
		VectorTransform( pattachments[ i ].vectors[ 2 ], m_bonetransform[ pattachments[ i ].bone ], v[ 3 ] );
		glBegin( GL_LINES );
		glColor3f( 1, 0, 0 );
		glVertex3fv( glm::value_ptr( v[ 0 ] ) );
		glColor3f( 1, 1, 1 );
		glVertex3fv( glm::value_ptr( v[ 1 ] ) );
		glColor3f( 1, 0, 0 );
		glVertex3fv( glm::value_ptr( v[ 0 ] ) );
		glColor3f( 1, 1, 1 );
		glVertex3fv( glm::value_ptr( v[ 2 ] ) );
		glColor3f( 1, 0, 0 );
		glVertex3fv( glm::value_ptr( v[ 0 ] ) );
		glColor3f( 1, 1, 1 );
		glVertex3fv( glm::value_ptr( v[ 3 ] ) );
		glEnd();

		glPointSize( 5 );
		glColor3f( 0, 1, 0 );
		glBegin( GL_POINTS );
		glVertex3fv( glm::value_ptr( v[ 0 ] ) );
		glEnd();
		glPointSize( 1 );
	}
}

void CStudioModelRenderer::DrawEyePosition()
{
	glDisable( GL_TEXTURE_2D );
	glDisable( GL_CULL_FACE );
	glDisable( GL_DEPTH_TEST );

	glPointSize( 7 );
	glColor3f( 1, 0, 1 );
	glBegin( GL_POINTS );
	glVertex3fv( glm::value_ptr( m_pStudioHdr->eyeposition ) );
	glEnd();
	glPointSize( 1 );
}

void CStudioModelRenderer::DrawHitBoxes()
{
	glDisable( GL_TEXTURE_2D );
	glDisable( GL_CULL_FACE );
	if( m_pRenderInfo->flTransparency < 1.0f )
		glDisable( GL_DEPTH_TEST );
	else
		glEnable( GL_DEPTH_TEST );

	glColor4f( 1, 0, 0, 0.5f );

	glPolygonMode( GL_FRONT_AND_BACK, GL_LINE );
	glEnable( GL_BLEND );
	glBlendFunc( GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA );

	for( int i = 0; i < m_pStudioHdr->numhitboxes; i++ )
	{
		mstudiobbox_t *pbboxes = m_pStudioHdr->GetHitBoxes();
		glm::vec3 v[ 8 ], v2[ 8 ];

		glm::vec3 bbmin = pbboxes[ i ].bbmin;
		glm::vec3 bbmax = pbboxes[ i ].bbmax;

		v[ 0 ][ 0 ] = bbmin[ 0 ];
		v[ 0 ][ 1 ] = bbmax[ 1 ];
		v[ 0 ][ 2 ] = bbmin[ 2 ];

		v[ 1 ][ 0 ] = bbmin[ 0 ];
		v[ 1 ][ 1 ] = bbmin[ 1 ];
		v[ 1 ][ 2 ] = bbmin[ 2 ];

		v[ 2 ][ 0 ] = bbmax[ 0 ];
		v[ 2 ][ 1 ] = bbmax[ 1 ];
		v[ 2 ][ 2 ] = bbmin[ 2 ];

		v[ 3 ][ 0 ] = bbmax[ 0 ];
		v[ 3 ][ 1 ] = bbmin[ 1 ];
		v[ 3 ][ 2 ] = bbmin[ 2 ];

		v[ 4 ][ 0 ] = bbmax[ 0 ];
		v[ 4 ][ 1 ] = bbmax[ 1 ];
		v[ 4 ][ 2 ] = bbmax[ 2 ];

		v[ 5 ][ 0 ] = bbmax[ 0 ];
		v[ 5 ][ 1 ] = bbmin[ 1 ];
		v[ 5 ][ 2 ] = bbmax[ 2 ];

		v[ 6 ][ 0 ] = bbmin[ 0 ];
		v[ 6 ][ 1 ] = bbmax[ 1 ];
		v[ 6 ][ 2 ] = bbmax[ 2 ];

		v[ 7 ][ 0 ] = bbmin[ 0 ];
		v[ 7 ][ 1 ] = bbmin[ 1 ];
		v[ 7 ][ 2 ] = bbmax[ 2 ];

		VectorTransform( v[ 0 ], m_bonetransform[ pbboxes[ i ].bone ], v2[ 0 ] );
		VectorTransform( v[ 1 ], m_bonetransform[ pbboxes[ i ].bone ], v2[ 1 ] );
		VectorTransform( v[ 2 ], m_bonetransform[ pbboxes[ i ].bone ], v2[ 2 ] );
		VectorTransform( v[ 3 ], m_bonetransform[ pbboxes[ i ].bone ], v2[ 3 ] );
		VectorTransform( v[ 4 ], m_bonetransform[ pbboxes[ i ].bone ], v2[ 4 ] );
		VectorTransform( v[ 5 ], m_bonetransform[ pbboxes[ i ].bone ], v2[ 5 ] );
		VectorTransform( v[ 6 ], m_bonetransform[ pbboxes[ i ].bone ], v2[ 6 ] );
		VectorTransform( v[ 7 ], m_bonetransform[ pbboxes[ i ].bone ], v2[ 7 ] );

		graphics::DrawBox( v2 );
	}
}

void CStudioModelRenderer::DrawNormals()
{
	glDisable( GL_TEXTURE_2D );

	glColor4f( 1.0f, 1.0f, 1.0f, 1.0f );
	glBegin( GL_LINES );

	for( int iBodyPart = 0; iBodyPart < m_pStudioHdr->numbodyparts; ++iBodyPart )
	{
		SetupModel( iBodyPart );

		if( m_pRenderInfo->pModel->IsV2026() )
		{
			if( const auto* pV2026Model = m_pRenderInfo->pModel->GetV2026Model( m_pModel ) )
			{
				SkinV2026Model( *pV2026Model );

				for( const auto& mesh : m_V2026Meshes )
				{
					for( size_t i = 0; i < mesh.positions.size(); ++i )
					{
						const auto absoluteNormalEnd = mesh.positions[ i ] + mesh.normals[ i ];

						glVertex3fv( glm::value_ptr( mesh.positions[ i ] ) );
						glVertex3fv( glm::value_ptr( absoluteNormalEnd ) );
					}
				}
			}

			continue;
		}

		auto pvertbone = ( const byte* ) ( m_pStudioHdr->GetData() + m_pModel->vertinfoindex );
		auto pnormbone = ( const byte* ) ( m_pStudioHdr->GetData() + m_pModel->norminfoindex );

		auto pMeshes = ( const mstudiomesh_t* ) ( m_pStudioHdr->GetData() + m_pModel->meshindex );

		auto pstudioverts = ( const glm::vec3* ) ( m_pStudioHdr->GetData() + m_pModel->vertindex );
		auto pstudionorms = ( const glm::vec3* ) ( m_pStudioHdr->GetData() + m_pModel->normindex );

		for (int i = 0; i < m_pModel->numverts; i++)
		{
			VectorTransform(pstudioverts[i], m_bonetransform[pvertbone[i]], m_pxformverts[i]);
		}

		for (int i = 0; i < m_pModel->numnorms; i++)
		{
			VectorRotate(pstudionorms[i], m_bonetransform[pnormbone[i]], m_xformnorms[i]);
		}

		for( int j = 0; j < m_pModel->nummesh; j++ )
		{
			auto& mesh = pMeshes[ j ];
			auto ptricmds = ( const short* ) ( m_pStudioHdr->GetData() + mesh.triindex );

			int i;

			while( i = *( ptricmds++ ) )
			{
				if (i < 0)
				{
					i = -i;
				}

				for (; i > 0; --i, ptricmds += 4)
				{
					const auto& vertex = m_pxformverts[ptricmds[0]];

					const auto absoluteNormalEnd = vertex + m_xformnorms[ptricmds[1]];

					glVertex3fv(glm::value_ptr(vertex));
					glVertex3fv(glm::value_ptr(absoluteNormalEnd));
				}
			}
		}
	}

	glEnd();
}

void CStudioModelRenderer::SetUpBones()
{
	static glm::vec3 pos[ MAXSTUDIOBONES ];
	static glm::vec4 q[ MAXSTUDIOBONES ];
					 
	static glm::vec3 pos2[ MAXSTUDIOBONES ];
	static glm::vec4 q2[ MAXSTUDIOBONES ];
	static glm::vec3 pos3[ MAXSTUDIOBONES ];
	static glm::vec4 q3[ MAXSTUDIOBONES ];
	static glm::vec3 pos4[ MAXSTUDIOBONES ];
	static glm::vec4 q4[ MAXSTUDIOBONES ];

	if( m_pRenderInfo->iSequence >= m_pStudioHdr->numseq )
	{
		m_pRenderInfo->iSequence = 0;
	}

	mstudioseqdesc_t* const pseqdesc = m_pStudioHdr->GetSequence( m_pRenderInfo->iSequence );

	switch( m_pRenderInfo->animScaleMode )
	{
	case studiomdl::StudioAnimScaleMode::Player: m_bFixedAnimScale = m_pRenderInfo->iSequence >= STUDIO_FIXED_SCALE_SEQUENCE; break;
	case studiomdl::StudioAnimScaleMode::Shop: m_bFixedAnimScale = m_pRenderInfo->iSequence >= STUDIO_FIXED_SCALE_SEQUENCE_SHOP; break;
	default: m_bFixedAnimScale = false; break;
	}

	const mstudioanim_t* panim = m_pRenderInfo->pModel->GetAnim( pseqdesc );

	//One blend set is numbones animation headers; STUDIO_ANIM_OFFSET32 headers are two mstudioanim_t wide.
	const int animStride = m_pStudioHdr->numbones * StudioAnimStride( *pseqdesc );

	if (pseqdesc->numblends == 9)
	{
		const auto f = m_pRenderInfo->flFrame;

		const auto blendX = static_cast<double>(m_pRenderInfo->iBlender[0]);
		const auto blendY = static_cast<double>(m_pRenderInfo->iBlender[1]);

		const mstudioanim_t* lastanim;

		double interpolantX;
		double interpolantY;

		if (blendX > 127.0)
		{
			interpolantX = blendX - 127.0 + blendX - 127.0;

			if (blendY > 127.0)
			{
				interpolantY = blendY - 127.0 + blendY - 127.0;

				auto panim4 = panim;
				if (pseqdesc->numblends > 4)
					panim4 += 4 * animStride;
				CalcRotations(pos, q, pseqdesc, panim4, f);

				auto panim5 = panim;
				if (pseqdesc->numblends > 5)
					panim5 += 5 * animStride;
				CalcRotations(pos2, q2, pseqdesc, panim5, f);

				auto panim7 = panim;
				if (pseqdesc->numblends > 7)
					panim7 += 7 * animStride;
				CalcRotations(pos3, q3, pseqdesc, panim7, f);

				lastanim = panim;
				if (pseqdesc->numblends > 8)
					lastanim += 8 * animStride;
			}
			else
			{
				interpolantY = blendY + blendY;

				auto panim1 = panim;
				if (pseqdesc->numblends > 1)
					panim1 += animStride;
				CalcRotations(pos, q, pseqdesc, panim1, f);

				auto panim2 = panim;
				if (pseqdesc->numblends > 2)
					panim2 += 2 * animStride;
				CalcRotations(pos2, q2, pseqdesc, panim2, f);

				auto panim4 = panim;
				if (pseqdesc->numblends > 4)
					panim4 += 4 * animStride;
				CalcRotations(pos3, q3, pseqdesc, panim4, f);

				lastanim = panim;
				if (pseqdesc->numblends > 5)
					lastanim += 5 * animStride;
			}
		}
		else
		{
			interpolantX = blendX + blendX;

			if (blendY <= 127.0)
			{
				interpolantY = blendY + blendY;

				CalcRotations(pos, q, pseqdesc, panim, f);

				auto panim1 = panim;
				if (pseqdesc->numblends > 1)
					panim1 += animStride;
				CalcRotations(pos2, q2, pseqdesc, panim1, f);

				auto panim3 = panim;
				if (pseqdesc->numblends > 3)
					panim3 += 3 * animStride;
				CalcRotations(pos3, q3, pseqdesc, panim3, f);

				lastanim = panim;
				if (pseqdesc->numblends > 4)
					lastanim += 4 * animStride;
			}
			else
			{
				interpolantY = blendY - 127.0 + blendY - 127.0;

				auto panim3 = panim;
				if (pseqdesc->numblends > 3)
					panim3 += 3 * animStride;
				CalcRotations(pos, q, pseqdesc, panim3, f);

				auto panim4 = panim;
				if (pseqdesc->numblends > 4)
					panim4 += 4 * animStride;
				CalcRotations(pos2, q2, pseqdesc, panim4, f);

				auto panim6 = panim;
				if (pseqdesc->numblends > 6)
					panim6 += 6 * animStride;
				CalcRotations(pos3, q3, pseqdesc, panim6, f);

				lastanim = panim;
				if (pseqdesc->numblends > 7)
					lastanim += 7 * animStride;
			}
		}

		CalcRotations(pos4, q4, pseqdesc, lastanim, f);

		const auto normalizedInterpolantX = interpolantX / 255.0;
		SlerpBones(q, pos, q2, pos2, normalizedInterpolantX);
		SlerpBones(q3, pos3, q4, pos4, normalizedInterpolantX);

		const auto normalizedInterpolantY = interpolantY / 255.0;
		SlerpBones(q, pos, q3, pos3, normalizedInterpolantY);
	}
	else
	{
		CalcRotations(pos, q, pseqdesc, panim, m_pRenderInfo->flFrame);

		if (pseqdesc->numblends > 1)
		{
			panim += animStride;
			CalcRotations(pos2, q2, pseqdesc, panim, m_pRenderInfo->flFrame);
			float s = m_pRenderInfo->iBlender[0] / 255.0;

			SlerpBones(q, pos, q2, pos2, s);

			if (pseqdesc->numblends == 4)
			{
				panim += animStride;
				CalcRotations(pos3, q3, pseqdesc, panim, m_pRenderInfo->flFrame);

				panim += animStride;
				CalcRotations(pos4, q4, pseqdesc, panim, m_pRenderInfo->flFrame);

				s = m_pRenderInfo->iBlender[0] / 255.0;
				SlerpBones(q3, pos3, q4, pos4, s);

				s = m_pRenderInfo->iBlender[1] / 255.0;
				SlerpBones(q, pos, q3, pos3, s);
			}
		}
	}

	const mstudiobone_t* const pbones = m_pStudioHdr->GetBones();

	glm::mat3x4 bonematrix;

	const bool bMerge = m_pRenderInfo->bMergeBones;

	for( int i = 0; i < m_pStudioHdr->numbones; i++ )
	{
		//client.dll StudioMergeBones (CGameStudioModelRenderer vtable +88, sub_1814F2CC0): a bone with the name of a
		//cached bone (case insensitive) copies its transform.
		if( bMerge )
		{
			int iCached = 0;

			for( ; iCached < m_iCachedBones; ++iCached )
			{
				if( !_strnicmp( pbones[ i ].name, m_szCachedBoneNames[ iCached ], sizeof( m_szCachedBoneNames[ iCached ] ) ) )
					break;
			}

			if( iCached < m_iCachedBones )
			{
				m_bonetransform[ i ] = m_cachedbonetransform[ iCached ];
				continue;
			}
		}

		QuaternionMatrix( q[ i ], bonematrix );

		bonematrix[ 0 ][ 3 ] = pos[ i ][ 0 ];
		bonematrix[ 1 ][ 3 ] = pos[ i ][ 1 ];
		bonematrix[ 2 ][ 3 ] = pos[ i ][ 2 ];

		if( pbones[ i ].parent == -1 )
		{
			m_bonetransform[ i ] = bonematrix;
		}
		else
		{
			R_ConcatTransforms( m_bonetransform[ pbones[ i ].parent ], bonematrix, m_bonetransform[ i ] );
		}
	}

	//client.dll StudioSaveBones (vtable +80, sub_1814F3B30): keep this model's bone names and transforms for the
	//models merged onto it.
	if( !bMerge )
	{
		m_iCachedBones = std::min( m_pStudioHdr->numbones, static_cast<int>( MAXSTUDIOBONES ) );

		for( int i = 0; i < m_iCachedBones; ++i )
		{
			strncpy( m_szCachedBoneNames[ i ], pbones[ i ].name, sizeof( m_szCachedBoneNames[ i ] ) - 1 );
			m_szCachedBoneNames[ i ][ sizeof( m_szCachedBoneNames[ i ] ) - 1 ] = '\0';
			m_cachedbonetransform[ i ] = m_bonetransform[ i ];
		}
	}
}

void CStudioModelRenderer::CalcRotations( glm::vec3* pos, glm::vec4* q, const mstudioseqdesc_t* const pseqdesc, const mstudioanim_t* panim, const float f )
{
	const int frame = ( int ) f;
	const float s = ( f - frame );

	// add in programatic controllers
	CalcBoneAdj();

	auto pbone = m_pStudioHdr->GetBones();

	const int stride = StudioAnimStride( *pseqdesc );
	const bool bWide = stride != 1;

	for( int i = 0; i < m_pStudioHdr->numbones; i++, pbone++, panim += stride )
	{
		CalcBoneQuaternion( frame, s, pbone, panim, bWide, q[ i ] );
		CalcBonePosition( frame, s, pbone, panim, bWide, pos[ i ] );
	}

	if( pseqdesc->motiontype & STUDIO_X )
		pos[ pseqdesc->motionbone ][ 0 ] = 0.0;
	if( pseqdesc->motiontype & STUDIO_Y )
		pos[ pseqdesc->motionbone ][ 1 ] = 0.0;
	if( pseqdesc->motiontype & STUDIO_Z )
		pos[ pseqdesc->motionbone ][ 2 ] = 0.0;
}

void CStudioModelRenderer::CalcBoneAdj()
{
	const auto* const pbonecontroller = m_pStudioHdr->GetBoneControllers();

	for( int j = 0; j < m_pStudioHdr->numbonecontrollers; j++ )
	{
		const auto i = pbonecontroller[ j ].index;

		float value;

		if( i <= 3 )
		{
			// check for 360% wrapping
			if( pbonecontroller[ j ].type & STUDIO_RLOOP )
			{
				value = m_pRenderInfo->iController[ i ] * ( 360.0 / 256.0 ) + pbonecontroller[ j ].start;
			}
			else
			{
				value = m_pRenderInfo->iController[ i ] / 255.0;
				if( value < 0 ) value = 0;
				if( value > 1.0 ) value = 1.0;
				value = ( 1.0 - value ) * pbonecontroller[ j ].start + value * pbonecontroller[ j ].end;
			}
			// Con_DPrintf( "%d %d %f : %f\n", m_controller[j], m_prevcontroller[j], value, dadt );
		}
		else
		{
			value = m_pRenderInfo->iMouth / 64.0;
			if( value > 1.0 ) value = 1.0;
			value = ( 1.0 - value ) * pbonecontroller[ j ].start + value * pbonecontroller[ j ].end;
			// Con_DPrintf("%d %f\n", mouthopen, value );
		}
		switch( pbonecontroller[ j ].type & STUDIO_TYPES )
		{
		case STUDIO_XR:
		case STUDIO_YR:
		case STUDIO_ZR:
			m_Adj[ j ] = value * ( Q_PI / 180.0 );
			break;
		case STUDIO_X:
		case STUDIO_Y:
		case STUDIO_Z:
			m_Adj[ j ] = value;
			break;
		}
	}
}

void CStudioModelRenderer::CalcBoneQuaternion( const int frame, const float s, const mstudiobone_t* const pbone, const mstudioanim_t* const panim, const bool bWide, glm::vec4& q )
{
	glm::vec3			angle1, angle2;

	for( int j = 0; j < 3; j++ )
	{
		const float flScale = m_bFixedAnimScale ? STUDIO_FIXED_ROTATION_SCALE : pbone->scale[ j + 3 ];

		const uint32_t offset = StudioAnimOffset( panim, bWide, j + 3 );

		if( offset == 0 )
		{
			angle2[ j ] = angle1[ j ] = pbone->value[ j + 3 ]; // default;
		}
		else
		{
			auto panimvalue = ( const mstudioanimvalue_t* ) ( ( const byte* ) panim + offset );
			auto k = frame;
			while( panimvalue->num.total <= k )
			{
				k -= panimvalue->num.total;
				panimvalue += panimvalue->num.valid + 1;
			}
			// Bah, missing blend!
			if( panimvalue->num.valid > k )
			{
				angle1[ j ] = panimvalue[ k + 1 ].value;

				if( panimvalue->num.valid > k + 1 )
				{
					angle2[ j ] = panimvalue[ k + 2 ].value;
				}
				else
				{
					if( panimvalue->num.total > k + 1 )
						angle2[ j ] = angle1[ j ];
					else
						angle2[ j ] = panimvalue[ panimvalue->num.valid + 2 ].value;
				}
			}
			else
			{
				angle1[ j ] = panimvalue[ panimvalue->num.valid ].value;
				if( panimvalue->num.total > k + 1 )
				{
					angle2[ j ] = angle1[ j ];
				}
				else
				{
					angle2[ j ] = panimvalue[ panimvalue->num.valid + 2 ].value;
				}
			}
			angle1[ j ] = pbone->value[ j + 3 ] + angle1[ j ] * flScale;
			angle2[ j ] = pbone->value[ j + 3 ] + angle2[ j ] * flScale;
		}

		if( pbone->bonecontroller[ j + 3 ] != -1 )
		{
			angle1[ j ] += m_Adj[ pbone->bonecontroller[ j + 3 ] ];
			angle2[ j ] += m_Adj[ pbone->bonecontroller[ j + 3 ] ];
		}
	}

	if( !VectorCompare( angle1, angle2 ) )
	{
		glm::vec4 q1, q2;

		AngleQuaternion( angle1, q1 );
		AngleQuaternion( angle2, q2 );
		QuaternionSlerp( q1, q2, s, q );
	}
	else
	{
		AngleQuaternion( angle1, q );
	}
}

void CStudioModelRenderer::CalcBonePosition( const int frame, const float s, const mstudiobone_t* const pbone, const mstudioanim_t* const panim, const bool bWide, glm::vec3& pos )
{
	for( int j = 0; j < 3; j++ )
	{
		pos[ j ] = pbone->value[ j ]; // default;

		const float flScale = m_bFixedAnimScale ? STUDIO_FIXED_POSITION_SCALE : pbone->scale[ j ];

		const uint32_t offset = StudioAnimOffset( panim, bWide, j );

		if( offset != 0 )
		{
			auto panimvalue = ( const mstudioanimvalue_t* ) ( ( const byte* ) panim + offset );

			auto k = frame;
			// find span of values that includes the frame we want
			while( panimvalue->num.total <= k )
			{
				k -= panimvalue->num.total;
				panimvalue += panimvalue->num.valid + 1;
			}
			// if we're inside the span
			if( panimvalue->num.valid > k )
			{
				// and there's more data in the span
				if( panimvalue->num.valid > k + 1 )
				{
					pos[ j ] += ( panimvalue[ k + 1 ].value * ( 1.0 - s ) + s * panimvalue[ k + 2 ].value ) * flScale;
				}
				else
				{
					pos[ j ] += panimvalue[ k + 1 ].value * flScale;
				}
			}
			else
			{
				// are we at the end of the repeating values section and there's another section with data?
				if( panimvalue->num.total <= k + 1 )
				{
					pos[ j ] += ( panimvalue[ panimvalue->num.valid ].value * ( 1.0 - s ) + s * panimvalue[ panimvalue->num.valid + 2 ].value ) * flScale;
				}
				else
				{
					pos[ j ] += panimvalue[ panimvalue->num.valid ].value * flScale;
				}
			}
		}
		if( pbone->bonecontroller[ j ] != -1 )
		{
			pos[ j ] += m_Adj[ pbone->bonecontroller[ j ] ];
		}
	}
}

void CStudioModelRenderer::SlerpBones( glm::vec4* q1, glm::vec3* pos1, glm::vec4* q2, glm::vec3* pos2, float s )
{
	glm::vec4 q3;

	if( s < 0 ) s = 0;
	else if( s > 1.0 ) s = 1.0;

	const float s1 = 1.0 - s;

	for( int i = 0; i < m_pStudioHdr->numbones; i++ )
	{
		QuaternionSlerp( q1[ i ], q2[ i ], s, q3 );
		q1[ i ] = q3;

		pos1[ i ] = pos1[ i ] * s1 + pos2[ i ] * s;
	}
}

void CStudioModelRenderer::SetupLighting()
{
	m_ambientlight = 32;
	m_shadelight = 192;

	m_lightcolor[ 0 ] = r_lighting_r.GetInt();
	m_lightcolor[ 1 ] = r_lighting_g.GetInt();
	m_lightcolor[ 2 ] = r_lighting_b.GetInt();

	for( int i = 0; i < m_pStudioHdr->numbones; i++ )
	{
		VectorIRotate( m_lightvec, m_bonetransform[ i ], m_blightvec[ i ] );
	}
}

void CStudioModelRenderer::SetupModel( int bodypart )
{
	if( bodypart > m_pStudioHdr->numbodyparts )
	{
		// Con_DPrintf ("CStudioModelRenderer::SetupModel: no such bodypart %d\n", bodypart);
		bodypart = 0;
	}

	m_iBodyPart = bodypart;
	m_pModel = m_pRenderInfo->pModel->GetModelByBodyPart( m_pRenderInfo->iBodygroup, bodypart );
}

unsigned int CStudioModelRenderer::DrawPoints( const bool bWireframe )
{
	if( m_pRenderInfo->pModel->IsV2026() )
	{
		return DrawPointsV2026( bWireframe );
	}

	unsigned int uiDrawnPolys = 0;

	auto pvertbone = ( ( byte * ) m_pStudioHdr + m_pModel->vertinfoindex );
	auto pnormbone = ( ( byte * ) m_pStudioHdr + m_pModel->norminfoindex );
	auto ptexture = m_pTextureHdr->GetTextures();

	auto pmesh = ( mstudiomesh_t * ) ( ( byte * ) m_pStudioHdr + m_pModel->meshindex );

	auto pstudioverts = ( const glm::vec3* ) ( ( const byte* ) m_pStudioHdr + m_pModel->vertindex );
	auto pstudionorms = ( const glm::vec3* ) ( ( const byte* ) m_pStudioHdr + m_pModel->normindex );

	auto pskinref = m_pTextureHdr->GetSkins();

	if( m_pRenderInfo->iSkin != 0 && m_pRenderInfo->iSkin < m_pTextureHdr->numskinfamilies )
		pskinref += ( m_pRenderInfo->iSkin * m_pTextureHdr->numskinref );

	//Nothing blended here: skip the vertex transform and lighting. The solid pass always transforms the vertices since
	//DrawShadows uses them right after.
	if( m_MeshPass == MeshPass::Transparent )
	{
		bool bAnyInPass = false;

		for( int j = 0; j < m_pModel->nummesh && !bAnyInPass; j++ )
		{
			const int texture = pskinref[ pmesh[ j ].skinref ];
			bAnyInPass = IsMeshInPass( GetMeshSortFlags( m_pRenderInfo->pModel, texture, ptexture[ texture ], GetTextureOverride( *m_pRenderInfo, texture ) ) );
		}

		if( !bAnyInPass )
			return 0;
	}

	for( int i = 0; i < m_pModel->numverts; i++ )
	{
		VectorTransform( pstudioverts[ i ], m_bonetransform[ pvertbone[ i ] ], m_pxformverts[ i ] );
	}

	//Environment maps need the normals in model space, indexed like the light values. A weapon paint can bring one.
	bool bEnvMaps = m_pRenderInfo->pModel->GetConfig().HasEnvMaps();

	for( int i = 0; !bEnvMaps && i < m_pRenderInfo->iNumTextureOverrides; ++i )
		bEnvMaps = m_pRenderInfo->pTextureOverrides[ i ].bEnvMap && m_pRenderInfo->pTextureOverrides[ i ].envCubeTexture != 0;

	if( bEnvMaps )
	{
		for( int i = 0; i < m_pModel->numnorms; i++ )
		{
			VectorRotate( pstudionorms[ i ], m_bonetransform[ pnormbone[ i ] ], m_xformnorms[ i ] );
		}
	}

	SortedMesh_t meshes[ MAXSTUDIOMESHES ];

	//
	// clip and draw all triangles
	//

	glm::vec3* lv = m_pvlightvalues;
	for( int j = 0; j < m_pModel->nummesh; j++ )
	{
		int flags = ptexture[ pskinref[ pmesh[ j ].skinref ] ].flags;

		meshes[ j ].pMesh = &pmesh[ j ];
		//Only used for sorting.
		meshes[ j ].flags = GetMeshSortFlags( m_pRenderInfo->pModel, pskinref[ pmesh[ j ].skinref ], ptexture[ pskinref[ pmesh[ j ].skinref ] ], GetTextureOverride( *m_pRenderInfo, pskinref[ pmesh[ j ].skinref ] ) );

		for( int i = 0; i < pmesh[ j ].numnorms; i++, ++lv, ++pstudionorms, pnormbone++ )
		{
			Lighting( *lv, *pnormbone, flags, *pstudionorms );

			// FIX: move this check out of the inner loop
			if (flags & STUDIO_NF_CHROME)
			{
				auto& c = m_chrome[reinterpret_cast<glm::vec3*>(lv) - m_pvlightvalues];

				Chrome(c, *pnormbone, *pstudionorms);
			}
		}
	}

	//Sort meshes by render modes so additive meshes are drawn after solid meshes.
	//Masked meshes are drawn before solid meshes.
	std::stable_sort( meshes, meshes + m_pModel->nummesh, CompareSortedMeshes );

	uiDrawnPolys += DrawMeshes( bWireframe, meshes, ptexture, pskinref );

	glDepthMask( GL_TRUE );

	return uiDrawnPolys;
}

unsigned int CStudioModelRenderer::DrawMeshes( const bool bWireframe, const SortedMesh_t* pMeshes, const mstudiotexture_t* pTextures, const short* pSkinRef )
{
	//Set here since it never changes. Much more efficient.
	if( bWireframe )
		glColor4f( r_wireframecolor_r.GetFloat() / 255.0f,
				   r_wireframecolor_g.GetFloat() / 255.0f,
				   r_wireframecolor_b.GetFloat() / 255.0f,
				   m_pRenderInfo->flTransparency );

	unsigned int uiDrawnPolys = 0;

	//Polygons may overlap, so make sure they can blend together. - Solokiller
	glDepthFunc( GL_LEQUAL );

	const CullState cullState = CullState::Save();

	for( int j = 0; j < m_pModel->nummesh; j++ )
	{
		if( !IsMeshInPass( pMeshes[ j ].flags ) )
			continue;

		auto pmesh = pMeshes[ j ].pMesh;
		auto ptricmds = ( short * ) ( ( byte * ) m_pStudioHdr + pmesh->triindex );

		const int rawTexIndex = pSkinRef[ pmesh->skinref ];
		const mstudiotexture_t& texture = pTextures[ rawTexIndex ];

		const TextureOverride* const pOverride = GetTextureOverride( *m_pRenderInfo, rawTexIndex );

		MeshMaterialState matState = ResolveMeshMaterialState(
			m_pRenderInfo->pModel,
			rawTexIndex,
			texture,
			m_pRenderInfo->iSequence,
			m_pRenderInfo->flFrame,
			pOverride );

		ApplyBodyPartUVScroll( matState, *m_pRenderInfo, m_iBodyPart, texture.flags );
		ApplyBodyPartTint( matState, *m_pRenderInfo, m_iBodyPart );

		//"#WWWHHH" textures: the coordinates are in texels of the size in the name (the model stores a 4x1 placeholder).
		int uvWidth, uvHeight;
		m_pRenderInfo->pModel->GetTextureUVSize( rawTexIndex, uvWidth, uvHeight );

		//A character hand texture can change that size (StudioDrawPoints_gpumesh: 1 / hand table size, sub_180B7E4D0).
		if( pOverride && pOverride->uvWidth > 0 && pOverride->uvHeight > 0 )
		{
			uvWidth = pOverride->uvWidth;
			uvHeight = pOverride->uvHeight;
		}

		const auto s = 1.0 / ( float ) uvWidth;
		const auto t = 1.0 / ( float ) uvHeight;

		const float flAlpha = m_pRenderInfo->flTransparency * matState.modA;

		ApplyMeshState( matState, flAlpha, cullState );

		if( ( texture.flags & STUDIO_NF_MASKED ) && !matState.bNoAlphaTest )
		{
			glEnable( GL_ALPHA_TEST );
			glAlphaFunc( GL_GREATER, 0.5f );
		}

		if( !bWireframe )
		{
			glBindTexture( GL_TEXTURE_2D, matState.textureId );
			if( matState.uOffset != 0.0f || matState.vOffset != 0.0f )
			{
				glTexParameteri( GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_REPEAT );
				glTexParameteri( GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_REPEAT );
			}
		}

		const bool bEnvMap = !bWireframe && matState.envCubeTexture != 0;

		if( bEnvMap )
			BeginEnvMap( matState.envCubeTexture, m_envTextureMatrix );

		int i;

		while( i = *( ptricmds++ ) )
		{
			if( i < 0 )
			{
				glBegin( GL_TRIANGLE_FAN );
				i = -i;
			}
			else
			{
				glBegin( GL_TRIANGLE_STRIP );
			}

			uiDrawnPolys += i - 2;

			for( ; i > 0; i--, ptricmds += 4 )
			{
				if( !bWireframe )
				{
					if( texture.flags & STUDIO_NF_CHROME )
					{
						const auto& c = m_chrome[ptricmds[1]];

						glTexCoord2f(c[0] + matState.uOffset, c[1] + matState.vOffset);
					}
					else
					{
						glTexCoord2f( ptricmds[ 2 ] * s + matState.uOffset, ptricmds[ 3 ] * t + matState.vOffset );
					}

					SetMeshVertexColor( matState, m_pvlightvalues[ ptricmds[ 1 ] ], flAlpha );

					if( bEnvMap )
						glNormal3fv( glm::value_ptr( m_xformnorms[ ptricmds[ 1 ] ] ) );
				}

				glVertex3fv( glm::value_ptr( m_pxformverts[ ptricmds[ 0 ] ] ) );
			}
			glEnd();
		}

		if( bEnvMap )
			EndEnvMap();

		if( ( texture.flags & STUDIO_NF_MASKED ) && !matState.bNoAlphaTest )
			glDisable( GL_ALPHA_TEST );

		RestoreMeshState( matState, cullState );
	}

	return uiDrawnPolys;
}

void CStudioModelRenderer::SkinV2026Model( const v2026::Model& model )
{
	const auto* pData = m_pRenderInfo->pModel->GetV2026Data();

	const size_t numBones = static_cast<size_t>( m_pStudioHdr->numbones );

	m_V2026SkinMatrices.resize( numBones );

	v2026::ComputeSkinMatrices( m_bonetransform, pData->inverseBindPose.data(), numBones, m_V2026SkinMatrices.data(), pData->meshScale );

	m_V2026Meshes.resize( model.meshes.size() );

	for( size_t i = 0; i < model.meshes.size(); ++i )
	{
		const auto& mesh = model.meshes[ i ];
		auto& skinned = m_V2026Meshes[ i ];

		skinned.positions.resize( mesh.vertices.size() );
		skinned.normals.resize( mesh.vertices.size() );

		v2026::SkinMesh( mesh, m_V2026SkinMatrices.data(), skinned.positions.data(), skinned.normals.data() );
	}
}

unsigned int CStudioModelRenderer::DrawPointsV2026( const bool bWireframe )
{
	const auto* pV2026Model = m_pRenderInfo->pModel->GetV2026Model( m_pModel );

	if( !pV2026Model )
	{
		return 0;
	}

	const auto ptexture = m_pTextureHdr->GetTextures();
	auto pskinref = m_pTextureHdr->GetSkins();

	if( m_pRenderInfo->iSkin != 0 && m_pRenderInfo->iSkin < m_pTextureHdr->numskinfamilies )
		pskinref += ( m_pRenderInfo->iSkin * m_pTextureHdr->numskinref );

	struct Draw
	{
		size_t mesh;
		const v2026::SubMesh* pSubMesh;
		int texture;
		int flags;
		int sortFlags;
	};

	std::vector<Draw> draws;

	for( size_t i = 0; i < pV2026Model->meshes.size(); ++i )
	{
		for( const auto& sub : pV2026Model->meshes[ i ].subMeshes )
		{
			const int texture = pskinref[ sub.skinref ];
			const int sortFlags = GetMeshSortFlags( m_pRenderInfo->pModel, texture, ptexture[ texture ], GetTextureOverride( *m_pRenderInfo, texture ) );

			if( IsMeshInPass( sortFlags ) )
				draws.push_back( { i, &sub, texture, ptexture[ texture ].flags, sortFlags } );
		}
	}

	if( draws.empty() )
		return 0;

	SkinV2026Model( *pV2026Model );

	//Same ordering as for version 10 models: masked before solid before additive.
	std::stable_sort( draws.begin(), draws.end(), []( const Draw& lhs, const Draw& rhs )
		{
			return CompareSortedMeshes( SortedMesh_t{ nullptr, lhs.sortFlags }, SortedMesh_t{ nullptr, rhs.sortFlags } );
		} );

	if( bWireframe )
		glColor4f( r_wireframecolor_r.GetFloat() / 255.0f,
				   r_wireframecolor_g.GetFloat() / 255.0f,
				   r_wireframecolor_b.GetFloat() / 255.0f,
				   m_pRenderInfo->flTransparency );

	unsigned int uiDrawnPolys = 0;

	//Polygons may overlap, so make sure they can blend together.
	glDepthFunc( GL_LEQUAL );

	const CullState cullState = CullState::Save();

	for( const auto& draw : draws )
	{
		const auto& mesh = pV2026Model->meshes[ draw.mesh ];
		auto& skinned = m_V2026Meshes[ draw.mesh ];
		const mstudiotexture_t& texture = ptexture[ draw.texture ];

		if( !bWireframe )
		{
			//Normals are in model space here, so the light vector doesn't need to be moved into bone space.
			skinned.light.resize( mesh.vertices.size() );

			const bool bChrome = ( draw.flags & STUDIO_NF_CHROME ) != 0;

			if( bChrome )
			{
				skinned.chrome.resize( mesh.vertices.size() );
			}

			for( size_t i = 0; i < mesh.vertices.size(); ++i )
			{
				Lighting( skinned.light[ i ], m_lightvec, draw.flags, skinned.normals[ i ] );

				if( bChrome )
				{
					ChromeV2026( skinned.chrome[ i ], mesh.vertices[ i ], skinned.normals[ i ] );
				}
			}
		}

		//Version 2026 coordinates are normalized, so a hand texture's coordinate size does not apply.
		MeshMaterialState matState = ResolveMeshMaterialState(
			m_pRenderInfo->pModel,
			draw.texture,
			texture,
			m_pRenderInfo->iSequence,
			m_pRenderInfo->flFrame,
			GetTextureOverride( *m_pRenderInfo, draw.texture ) );

		ApplyBodyPartUVScroll( matState, *m_pRenderInfo, m_iBodyPart, texture.flags );
		ApplyBodyPartTint( matState, *m_pRenderInfo, m_iBodyPart );

		const float flAlpha = m_pRenderInfo->flTransparency * matState.modA;

		ApplyMeshState( matState, flAlpha, cullState );

		if( ( texture.flags & STUDIO_NF_MASKED ) && !matState.bNoAlphaTest )
		{
			glEnable( GL_ALPHA_TEST );
			glAlphaFunc( GL_GREATER, 0.5f );
		}

		if( !bWireframe )
		{
			glBindTexture( GL_TEXTURE_2D, matState.textureId );
			if( matState.uOffset != 0.0f || matState.vOffset != 0.0f )
			{
				glTexParameteri( GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_REPEAT );
				glTexParameteri( GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_REPEAT );
			}
		}

		const bool bEnvMap = !bWireframe && matState.envCubeTexture != 0;

		if( bEnvMap )
			BeginEnvMap( matState.envCubeTexture, m_envTextureMatrix );

		glBegin( GL_TRIANGLES );

		for( uint32_t i = 0; i < draw.pSubMesh->indexCount; ++i )
		{
			const uint32_t vertexIndex = mesh.indices[ draw.pSubMesh->firstIndex + i ];

			if( !bWireframe )
			{
				if( draw.flags & STUDIO_NF_CHROME )
				{
					const auto& c = skinned.chrome[ vertexIndex ];

					glTexCoord2f( c[ 0 ] + matState.uOffset, c[ 1 ] + matState.vOffset );
				}
				else
				{
					//Version 2026 texture coordinates are already normalized, v = 0 is the top row (the first row uploaded)
					glTexCoord2f( mesh.vertices[ vertexIndex ].uv.x + matState.uOffset, mesh.vertices[ vertexIndex ].uv.y + matState.vOffset );
				}

				SetMeshVertexColor( matState, skinned.light[ vertexIndex ], flAlpha );

				//Version 2026 normals are already in model space.
				if( bEnvMap )
					glNormal3fv( glm::value_ptr( skinned.normals[ vertexIndex ] ) );
			}

			glVertex3fv( glm::value_ptr( skinned.positions[ vertexIndex ] ) );
		}

		glEnd();

		if( bEnvMap )
			EndEnvMap();

		uiDrawnPolys += draw.pSubMesh->indexCount / 3;

		if( ( texture.flags & STUDIO_NF_MASKED ) && !matState.bNoAlphaTest )
			glDisable( GL_ALPHA_TEST );

		RestoreMeshState( matState, cullState );
	}

	glDepthMask( GL_TRUE );

	return uiDrawnPolys;
}

void CStudioModelRenderer::ChromeV2026( glm::vec2& chrome, const v2026::Vertex& vertex, const glm::vec3& normal )
{
	//Chrome coordinates are calculated per bone, from the position of that bone. A vertex that is moved by several bones gets the
	//weighted average of the coordinates of each of them, the same way its position is blended.
	const unsigned total = vertex.weights[ 0 ] + vertex.weights[ 1 ] + vertex.weights[ 2 ] + vertex.weights[ 3 ];

	chrome = glm::vec2( 0 );

	for( int i = 0; i < 4; ++i )
	{
		//Same rule as for skinning: if nothing is weighted the first bone is used
		if( !vertex.weights[ i ] && !( total == 0 && i == 0 ) )
		{
			continue;
		}

		const float weight = total ? static_cast<float>( vertex.weights[ i ] ) / static_cast<float>( total ) : 1.0f;
		const int bone = vertex.bones[ i ];

		glm::vec3 boneSpaceNormal;
		VectorIRotate( normal, m_bonetransform[ bone ], boneSpaceNormal );

		glm::vec2 boneChrome;
		Chrome( boneChrome, bone, boneSpaceNormal );

		chrome += weight * boneChrome;
	}
}

unsigned int CStudioModelRenderer::InternalDrawShadowsV2026()
{
	const auto* pV2026Model = m_pRenderInfo->pModel->GetV2026Model( m_pModel );

	if( !pV2026Model )
	{
		return 0;
	}

	SkinV2026Model( *pV2026Model );

	unsigned int drawnPolys = 0;

	//Always at the entity origin
	const auto lightSampleHeight = m_pRenderInfo->vecOrigin.z;
	const auto shadowHeight = lightSampleHeight + 1.0;

	for( size_t i = 0; i < pV2026Model->meshes.size(); ++i )
	{
		const auto& mesh = pV2026Model->meshes[ i ];
		const auto& skinned = m_V2026Meshes[ i ];

		for( const auto& sub : mesh.subMeshes )
		{
			drawnPolys += sub.indexCount / 3;

			glBegin( GL_TRIANGLES );

			for( uint32_t k = 0; k < sub.indexCount; ++k )
			{
				const auto vertex{ skinned.positions[ mesh.indices[ sub.firstIndex + k ] ] };

				const auto lightDistance = vertex.z - lightSampleHeight;

				glm::vec3 point;

				point.x = vertex.x - m_lightvec.x * lightDistance;
				point.y = vertex.y - m_lightvec.y * lightDistance;
				point.z = shadowHeight;

				glVertex3fv( glm::value_ptr( point ) );
			}

			glEnd();
		}
	}

	return drawnPolys;
}

unsigned int CStudioModelRenderer::DrawShadows(const bool fixZFighting, const bool wireframe)
{
	if (!(m_pStudioHdr->flags & EF_NOSHADELIGHT))
	{
		GLint oldDepthMask;
		glGetIntegerv(GL_DEPTH_WRITEMASK, &oldDepthMask);

		if (fixZFighting)
		{
			glDepthMask(GL_FALSE);
		}
		else
		{
			glDepthMask(GL_TRUE);
		}

		const float r_blend = m_pRenderInfo->flTransparency;

		const auto alpha = 0.5 * r_blend;

		glDisable(GL_TEXTURE_2D);
		glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
		glEnable(GL_BLEND);

		if (wireframe)
		{
			glColor4f(r_wireframecolor_r.GetFloat() / 255.0f,
				r_wireframecolor_g.GetFloat() / 255.0f,
				r_wireframecolor_b.GetFloat() / 255.0f,
				m_pRenderInfo->flTransparency);
		}
		else
		{
			//Render shadows as black
			glColor4f(0.f, 0.f, 0.f, alpha);
		}

		glDepthFunc(GL_LESS);

		const auto drawnPolys = InternalDrawShadows();

		glDepthFunc(GL_LEQUAL);

		glEnable(GL_TEXTURE_2D);
		glDisable(GL_BLEND);
		glColor4f(1.f, 1.f, 1.f, 1.f);
		glShadeModel(GL_SMOOTH);

		glDepthMask(static_cast<GLboolean>(oldDepthMask));

		return drawnPolys;
	}
	else
	{
		return 0;
	}
}

unsigned int CStudioModelRenderer::InternalDrawShadows()
{
	if( m_pRenderInfo->pModel->IsV2026() )
	{
		return InternalDrawShadowsV2026();
	}

	unsigned int drawnPolys = 0;

	//Always at the entity origin
	const auto lightSampleHeight = m_pRenderInfo->vecOrigin.z;
	const auto shadowHeight = lightSampleHeight + 1.0;

	for (int mesh = 0; mesh < m_pModel->nummesh; ++mesh)
	{
		auto v4 = reinterpret_cast<mstudiomesh_t*>(m_pStudioHdr->GetData() + m_pModel->meshindex) + mesh;
		drawnPolys += v4->numtris;

		auto triCmds = reinterpret_cast<short*>(m_pStudioHdr->GetData() + v4->triindex);

		for (int i; (i = *triCmds++) != 0;)
		{
			if (i < 0)
			{
				i = -i;
				glBegin(GL_TRIANGLE_FAN);
			}
			else
			{
				glBegin(GL_TRIANGLE_STRIP);
			}

			for (; i > 0; --i, triCmds += 4)
			{
				const auto vertex{m_pxformverts[triCmds[0]]};

				const auto lightDistance = vertex.z - lightSampleHeight;

				glm::vec3 point;

				point.x = vertex.x - m_lightvec.x * lightDistance;
				point.y = vertex.y - m_lightvec.y * lightDistance;
				point.z = shadowHeight;

				glVertex3fv(glm::value_ptr(point));
			}

			glEnd();
		}
	}

	return drawnPolys;
}

void CStudioModelRenderer::Lighting( glm::vec3& lv, int bone, int flags, const glm::vec3& normal )
{
	Lighting( lv, m_blightvec[ bone ], flags, normal );
}

void CStudioModelRenderer::Lighting( glm::vec3& lv, const glm::vec3& lightvec, int flags, const glm::vec3& normal )
{
	const float ambient = std::max( 0.1f, ( float ) m_ambientlight / 255.0f ); // to avoid divison by zero
	const float shade = m_shadelight / 255.0f;
	glm::vec3 illum{ ambient };

	if( flags & STUDIO_NF_FULLBRIGHT )
	{
		lv = glm::vec3{ 1, 1, 1 };
		return;
	}
	else if( flags & STUDIO_NF_FLATSHADE )
	{
		VectorMA( illum, 0.8f, glm::vec3{ shade }, illum );
	}
	else
	{
		auto lightcos = glm::dot( normal, lightvec ); // -1 colinear, 1 opposite

		if( lightcos > 1.0f ) lightcos = 1;

		illum += m_shadelight / 255.0f;

		auto r = m_flLambert;
		if( r < 1.0f ) r = 1.0f;
		lightcos = ( lightcos + ( r - 1.0f ) ) / r; // do modified hemispherical lighting
		if( lightcos > 0.0f ) VectorMA( illum, -lightcos, glm::vec3{ shade }, illum );

		if( illum[ 0 ] <= 0 ) illum[ 0 ] = 0;
		if( illum[ 1 ] <= 0 ) illum[ 1 ] = 0;
		if( illum[ 2 ] <= 0 ) illum[ 2 ] = 0;
	}

	float max = VectorMax( illum );

	if( max > 1.0f )
		lv = illum * ( 1.0f / max );
	else lv = illum;

	const glm::vec3 lightcolor{ m_lightcolor.GetRed() / 255.0f, m_lightcolor.GetGreen() / 255.0f, m_lightcolor.GetBlue() / 255.0f };

	lv *= lightcolor;
}


void CStudioModelRenderer::Chrome( glm::vec2& chrome, int bone, const glm::vec3& normal )
{
	if( m_chromeage[ bone ] != m_uiModelsDrawnCount )
	{
		// calculate vectors from the viewer to the bone. This roughly adjusts for position
		// vector pointing at bone in world reference frame
		auto tmp = m_vecViewerOrigin * -1.0f;

		tmp[ 0 ] += m_bonetransform[ bone ][ 0 ][ 3 ];
		tmp[ 1 ] += m_bonetransform[ bone ][ 1 ][ 3 ];
		tmp[ 2 ] += m_bonetransform[ bone ][ 2 ][ 3 ];

		VectorNormalize( tmp );
		// g_chrome t vector in world reference frame
		auto chromeupvec = glm::cross( tmp, -m_vecViewerRight );
		VectorNormalize( chromeupvec );
		// g_chrome s vector in world reference frame
		auto chromerightvec = glm::cross( tmp, chromeupvec );
		VectorNormalize( chromerightvec );

		VectorIRotate( -chromeupvec, m_bonetransform[ bone ], m_chromeup[ bone ] );
		VectorIRotate( chromerightvec, m_bonetransform[ bone ], m_chromeright[ bone ] );

		m_chromeage[ bone ] = m_uiModelsDrawnCount;
	}

	// calc s coord
	auto n = glm::dot( normal, m_chromeright[ bone ] );
	chrome[ 0 ] = ( n + 1.0 ) * 0.5;

	// calc t coord
	n = glm::dot( normal, m_chromeup[ bone ] );
	chrome[ 1 ] = ( n + 1.0 ) * 0.5;
}
}