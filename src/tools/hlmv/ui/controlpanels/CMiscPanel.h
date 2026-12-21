#ifndef CONTROLPANELS_CMISCPANEL_H
#define CONTROLPANELS_CMISCPANEL_H

#include "cvar/CVar.h"

#include "CBaseControlPanel.h"

class wxCheckBox;
class wxChoice;

namespace hlmv
{
/**
*	CSO "Misc" tab: settings that change how the game poses or places the model.
*	Bone scaling: the fixed animation scales of later CSO player and shop sequences (picked per model, not saved).
*	Left Hand View: the game's cl_righthand; off mirrors the model like a right handed view model (saved as the cvar).
*	Gun Smoke: the game's client command "gunsmoke" (the gunsmoke cvar).
*/
class CMiscPanel final : public CBaseControlPanel, public cvar::ICVarHandler
{
public:
	CMiscPanel( wxWindow* pParent, CModelViewerApp* const pHLMV );
	~CMiscPanel();

	void InitializeUI() override;

private:
	void UpdateLeftHandView();

	/**
	*	The gunsmoke cvar's checkbox: checked when on, greyed when the model's data has no "smoke".
	*/
	void UpdateGunSmoke();

	void OnBoneScalingChanged( wxCommandEvent& event );
	void OnLeftHandViewChanged( wxCommandEvent& event );
	void OnGunSmokeChanged( wxCommandEvent& event );

	void HandleCVar( cvar::CCVar& cvar, const char* pszOldValue, float flOldValue ) override final;

private:
	wxChoice* m_pBoneScaling;
	wxCheckBox* m_pLeftHandView;
	wxCheckBox* m_pGunSmoke;

private:
	CMiscPanel( const CMiscPanel& ) = delete;
	CMiscPanel& operator=( const CMiscPanel& ) = delete;
};
}

#endif //CONTROLPANELS_CMISCPANEL_H
