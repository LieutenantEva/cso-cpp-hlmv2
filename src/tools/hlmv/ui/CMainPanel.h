#ifndef CMAINPANEL_H
#define CMAINPANEL_H

#include "wxHLMV.h"

#include <vector>

#include <wx/notebook.h>

#include "shared/Utility.h"

#include "shared/renderer/studiomodel/IStudioModelRendererListener.h"

#include "controlpanels/CBaseControlPanel.h"

#include "C3DView.h"

namespace hlmv
{
class CModelViewerApp;

class CModelDisplayPanel;
class CModelDataPanel;
class CGlobalFlagsPanel;
class CBodyPartsPanel;
class CBonesPanel;
class CAttachmentsPanel;
class CHitboxesPanel;
class CTexturesPanel;
class CSequencesPanel;
class CViewModelPartsPanel;
class CWeaponPaintPanel;
class CCharacterHandsPanel;
class CModelInfoPanel;
class CMiscPanel;
class CWeaponPanel;
class CEffectsPanel;
class CCSOTexturesPanel;

class CMainPanel final : public wxPanel, public studiomdl::IStudioModelRendererListener
{
public:
	static const glm::vec3 DEFAULT_LIGHT_VECTOR;

public:
	CMainPanel( wxWindow* pParent, CModelViewerApp* const pHLMV );
	~CMainPanel();

	const CModelViewerApp* GetHLMV() const { return m_pHLMV; }
	CModelViewerApp* GetHLMV() { return m_pHLMV; }

	void RunFrame();

	/**
	*	The control panel shown: the selected page of the selected root tab (GoldSrc or CSO). Null if none.
	*/
	CBaseControlPanel* GetCurrentControlPanel() const;

	CModelDisplayPanel*		GetModelDisplayPanel() { return m_pModelDisplay; }
	CGlobalFlagsPanel*		GetGlobalFlagsPanel() { return m_pGlobalFlags; }
	CBodyPartsPanel*		GetBodyPartsPanel() { return m_pBodyParts; }
	CBonesPanel*			GetBonesPanel() { return m_pBones; }
	CAttachmentsPanel*		GetAttachmentsPanel() { return m_pAttachments; }
	CTexturesPanel*			GetTexturesPanel() { return m_pTextures; }
	CSequencesPanel*		GetSequencesPanel() { return m_pSequencesPanel; }
	CViewModelPartsPanel*	GetViewModelPartsPanel() { return m_pViewModelParts; }
	CWeaponPaintPanel*		GetWeaponPaintPanel() { return m_pWeaponPaint; }
	CCharacterHandsPanel*	GetCharacterHandsPanel() { return m_pCharacterHands; }
	CModelInfoPanel*		GetModelInfoPanel() { return m_pModelInfo; }
	CMiscPanel*				GetMiscPanel() { return m_pMisc; }
	CCSOTexturesPanel*		GetCSOTexturesPanel() { return m_pCSOTextures; }

	void SaveWindowSettings();

	bool LoadModel( const wxString& szFilename );

	void FreeModel();

	void InitializeUI();

	void PageChanged( wxBookCtrlEvent& event );

	bool LoadBackgroundTexture( const wxString& szFilename );
	void UnloadBackgroundTexture();

	bool LoadGroundTexture( const wxString& szFilename );
	void UnloadGroundTexture();

	void SaveUVMap( const wxString& szFilename, const int iTexture );

	void TakeScreenshot();

protected:
	wxDECLARE_EVENT_TABLE();

private:
	/*
	*	Helper function to inform all control panels.
	*	Important: pass by reference.
	*/
	template<typename FUNC, typename... ARGS>
	void ForEachPanel( FUNC func, ARGS&... args )
	{
		for( auto pPanel : m_Panels )
		{
			( pPanel->*func )( args... );
		}
	}

	/**
	*	Tells the panels that stopped or started being shown, after a root tab or a page changed.
	*/
	void UpdateActivePanel();

	void OnPostDraw( studiomdl::IStudioModelRenderer& renderer, const studiomdl::CModelRenderInfo& info ) override final;

	void ViewOriginChanged( wxCommandEvent& event );

	void ResetLightVector( wxCommandEvent& event );

	void OnGoFullscreen(wxCommandEvent& event);

	void OnCloseFullscreenWindow(wxCloseEvent& event);

private:
	CModelViewerApp* const m_pHLMV;

	C3DView* m_p3DView;

	wxPanel* m_pControlPanel;

	wxPanel* m_pMainControlBar;

	wxRadioBox* m_pViewOrigin;

	wxButton* m_pGoFullscreen;

	unsigned int m_uiOldDrawnPolys = -1;

	wxStaticText* m_pDrawnPolys;

	long long m_iLastFPSUpdate = GetCurrentTick();
	unsigned int m_uiCurrentFPS = 0;

	wxStaticText* m_pFPS;

	wxStaticText* m_pLightVector;

	glm::vec3 m_vecPrevLightVec;

	wxButton* m_pResetLightVector;

	//Root tabs: GoldSrc (the studio model itself) and CSO (what Counter-Strike Online adds), each a notebook of panels.
	wxNotebook* m_pRootPanels;
	wxNotebook* m_pGoldSrcPanels;
	wxNotebook* m_pCSOPanels;

	std::vector<CBaseControlPanel*> m_Panels;	//All panels, GoldSrc first.
	CBaseControlPanel* m_pActivePanel = nullptr;

	CModelDisplayPanel*		m_pModelDisplay;
	CModelDataPanel*		m_pModelData;
	CGlobalFlagsPanel*		m_pGlobalFlags;
	CBodyPartsPanel*		m_pBodyParts;
	CBonesPanel*			m_pBones;
	CAttachmentsPanel*		m_pAttachments;
	CHitboxesPanel*			m_pHitboxes;
	CTexturesPanel*			m_pTextures;
	CSequencesPanel*		m_pSequencesPanel;
	CViewModelPartsPanel*	m_pViewModelParts;
	CWeaponPaintPanel*		m_pWeaponPaint;
	CCharacterHandsPanel*	m_pCharacterHands;
	CModelInfoPanel*		m_pModelInfo;
	CWeaponPanel*			m_pWeapon;
	CEffectsPanel*			m_pEffects;
	CMiscPanel*				m_pMisc;
	CCSOTexturesPanel*		m_pCSOTextures;

private:
	CMainPanel( const CMainPanel& ) = delete;
	CMainPanel& operator=( const CMainPanel& ) = delete;
};
}

#endif //CMAINPANEL_H