#ifndef CONTROLPANELS_CCSOTEXTURESPANEL_H
#define CONTROLPANELS_CCSOTEXTURESPANEL_H

#include "CBaseControlPanel.h"

class wxChoice;
class wxSlider;
class wxSpinCtrl;
class wxSpinCtrlDouble;
class wxSpinEvent;
class wxSpinDoubleEvent;
class wxStaticText;
class wxTextCtrl;
class CStudioModelEntity;

namespace hlmv
{
/**
*	CSO "Textures" tab: the Textures tab's texture view, showing what the game draws (a weapon paint or hand texture
*	replaces the model's), with what CSO adds to a texture: the "$" name state, the "@NNN" environment map, common.json
*	materials, UV scroll per texture and per bodypart. Texture names can't be renamed, so the environment map can only
*	be previewed. All changes are live tweaks: never saved, discarded by File > Reload Model.
*/
class CCSOTexturesPanel final : public CBaseControlPanel
{
public:
	CCSOTexturesPanel( wxWindow* pParent, CModelViewerApp* const pHLMV );
	~CCSOTexturesPanel();

	MouseOpFlags_t GetAllowedMouseOperations() const override final { return MOUSEOPF_NONE; }

	void PanelActivated() override;

	void PanelDeactivated() override;

	void InitializeUI() override;

	void SetTexture( int iIndex );

	void SetScale( int iScale, const bool bSetSlider = true );

private:
	CStudioModelEntity* GetEntity() const;

	void UpdateTextureInfo();

	void RefreshScrollBodyParts();
	void UpdateScrollControls();

	//A live tweak was made: flags the model as changed, so Reload Model and loading another model ask first.
	void MarkChanged();

	void OnTextureChanged( wxCommandEvent& event );
	void OnScaleChanged( wxCommandEvent& event );
	void OnEnvMapPreviewChanged( wxCommandEvent& event );
	void OnUVScrollChanged( wxSpinDoubleEvent& event );
	void OnScrollBodyPartChanged( wxCommandEvent& event );
	void OnScrollSpeedChanged( wxSpinEvent& event );

private:
	wxStaticText* m_pTextureSize;
	wxChoice* m_pTexture;

	wxStaticText* m_pScaleTextureViewSize;
	wxSlider* m_pScaleTextureView;

	wxTextCtrl* m_pTextureInfo;

	wxChoice* m_pEnvMapPreview;

	wxSpinCtrlDouble* m_pUVScrollU;
	wxSpinCtrlDouble* m_pUVScrollV;

	wxChoice* m_pScrollBodyPart;
	wxSpinCtrl* m_pScrollU;
	wxSpinCtrl* m_pScrollV;
	wxStaticText* m_pScrollInfo;

	bool m_bUpdating = false;	//Set while the controls are filled in, so their events are ignored.

private:
	CCSOTexturesPanel( const CCSOTexturesPanel& ) = delete;
	CCSOTexturesPanel& operator=( const CCSOTexturesPanel& ) = delete;
};
}

#endif //CONTROLPANELS_CCSOTEXTURESPANEL_H
