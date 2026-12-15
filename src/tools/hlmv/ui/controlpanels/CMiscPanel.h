#ifndef CONTROLPANELS_CMISCPANEL_H
#define CONTROLPANELS_CMISCPANEL_H

#include "cvar/CVar.h"

#include "CBaseControlPanel.h"

class wxCheckBox;
class wxChoice;
class wxFlexGridSizer;
class wxScrolledWindow;

namespace hlmv
{
/**
*	CSO "Misc" tab: settings that change how the game poses or places the model.
*	Bone scaling: the fixed animation scales of later CSO player and shop sequences (picked per model, not saved).
*	Left Hand View: the game's cl_righthand; off mirrors the model like a right handed view model (saved as the cvar).
*	Weapon and fire state: always shown. "Weapon" (the built-in weaponId from the json's "weaponIds", labelled from
*	Item.csv), then "Variable" (a "variables" entry of the model's client json: event args, weapon mode...) and
*	its "Value", like a body part and its sub-model, with the variable's note; the values pick the fire sounds; "Auto" uses the json's bySequence rules, else its default. Rows that cannot be set (random rolls, a
*	single weapon, no client data) are greyed out, not hidden.
*	Layout: the settings, then one column per data source side by side (client data = client.dll, engine data =
*	hw.dll, server data = mp.dll), each scrolling vertically since the notebook's height is fixed.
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
	*	The gunsmoke cvar's checkbox: checked when on, greyed when the model's client data has no "smoke".
	*/
	void UpdateGunSmoke();

	/**
	*	Fills the client, engine and server data columns for the current model.
	*/
	void UpdateFireState();

	void UpdateClientData();
	void UpdateEngineData();
	void UpdateServerData();

	/**
	*	A vertically scrolling column (empty; see BeginDataColumn); pGrid is reset.
	*/
	wxScrolledWindow* CreateDataColumn( wxFlexGridSizer*& pGrid );

	/**
	*	Clears a column, adds its heading and a new grid (pGrid).
	*/
	void BeginDataColumn( wxScrolledWindow* pColumn, wxFlexGridSizer*& pGrid, const wxString& heading );

	/**
	*	Lays out a filled column: its width fits the grid, its height follows the tab.
	*/
	void EndDataColumn( wxScrolledWindow* pColumn );

	void OnBoneScalingChanged( wxCommandEvent& event );
	void OnLeftHandViewChanged( wxCommandEvent& event );
	void OnGunSmokeChanged( wxCommandEvent& event );

	void HandleCVar( cvar::CCVar& cvar, const char* pszOldValue, float flOldValue ) override final;

private:
	wxChoice* m_pBoneScaling;
	wxCheckBox* m_pLeftHandView;
	wxCheckBox* m_pGunSmoke;
	wxScrolledWindow* m_pClientColumn;
	wxScrolledWindow* m_pEngineColumn;
	wxScrolledWindow* m_pServerColumn;
	wxFlexGridSizer* m_pClientGrid;
	wxFlexGridSizer* m_pEngineGrid;
	wxFlexGridSizer* m_pServerGrid;
	int m_iClientVariable = 0;	//Variable shown in the client data column (index among those other than weaponId).

private:
	CMiscPanel( const CMiscPanel& ) = delete;
	CMiscPanel& operator=( const CMiscPanel& ) = delete;
};
}

#endif //CONTROLPANELS_CMISCPANEL_H
