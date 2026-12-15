#ifndef CONTROLPANELS_CMISCPANEL_H
#define CONTROLPANELS_CMISCPANEL_H

#include "cvar/CVar.h"

#include "CBaseControlPanel.h"

class wxCheckBox;
class wxChoice;
class wxFlexGridSizer;

namespace hlmv
{
/**
*	CSO "Misc" tab: settings that change how the game poses or places the model.
*	Bone scaling: the fixed animation scales of later CSO player and shop sequences (picked per model, not saved).
*	Left Hand View: the game's cl_righthand; off mirrors the model like a right handed view model (saved as the cvar).
*	Fire state: one choice per settable "variables" entry of the model's client json (event args, weapon mode...),
*	which picks the fire sounds; "Auto" uses the json's bySequence rules, else its default.
*/
class CMiscPanel final : public CBaseControlPanel, public cvar::ICVarHandler
{
public:
	CMiscPanel( wxWindow* pParent, CModelViewerApp* const pHLMV );
	~CMiscPanel();

	void InitializeUI() override;

private:
	void UpdateLeftHandView();
	void UpdateFireState();

	void OnBoneScalingChanged( wxCommandEvent& event );
	void OnLeftHandViewChanged( wxCommandEvent& event );

	void HandleCVar( cvar::CCVar& cvar, const char* pszOldValue, float flOldValue ) override final;

private:
	wxChoice* m_pBoneScaling;
	wxCheckBox* m_pLeftHandView;
	wxFlexGridSizer* m_pFireStateSizer;

private:
	CMiscPanel( const CMiscPanel& ) = delete;
	CMiscPanel& operator=( const CMiscPanel& ) = delete;
};
}

#endif //CONTROLPANELS_CMISCPANEL_H
