#ifndef CONTROLPANELS_CWEAPONPANEL_H
#define CONTROLPANELS_CWEAPONPANEL_H

#include <string>

#include "CBaseControlPanel.h"

class wxButton;
class wxChoice;
class wxStaticText;
class wxTextCtrl;

namespace hlmv
{
/**
*	CSO "Weapon State" tab: which weapon the model stands for, and the state its events and effects see.
*	Weapon: "Variant" (the model itself, or a model name drawn with it: hw.dll's skin models) and "In-game" (the weapon id,
*	"gameId" of the data, named from Item.csv).
*	Variables: the "variables" of the model, its parts and its attached models. "Auto" uses the data's "setBySequences"
*	rules, else its default. A picked value is marked "*". Rows without a choice are greyed out, not hidden.
*/
class CWeaponPanel final : public CBaseControlPanel
{
public:
	CWeaponPanel( wxWindow* pParent, CModelViewerApp* const pHLMV );

	void InitializeUI() override;
	void PanelActivated() override;

private:
	void UpdateWeapon();

	/**
	*	Fills the three variable dropdowns, the note and the reset button.
	*/
	void UpdateVariables();

	void OnVariantChanged( wxCommandEvent& event );
	void OnGameIdChanged( wxCommandEvent& event );
	void OnModelChanged( wxCommandEvent& event );
	void OnVariableChanged( wxCommandEvent& event );
	void OnValueChanged( wxCommandEvent& event );
	void OnResetAll( wxCommandEvent& event );

private:
	wxChoice* m_pVariant;
	wxChoice* m_pGameId;
	wxChoice* m_pModel;
	wxChoice* m_pVariable;
	wxChoice* m_pValue;
	wxTextCtrl* m_pNote;
	wxButton* m_pResetAll;

	//What the dropdowns show, kept by name when the lists are rebuilt.
	std::string m_SelectedModel;
	std::string m_SelectedVariable;

private:
	CWeaponPanel( const CWeaponPanel& ) = delete;
	CWeaponPanel& operator=( const CWeaponPanel& ) = delete;
};
}

#endif //CONTROLPANELS_CWEAPONPANEL_H
