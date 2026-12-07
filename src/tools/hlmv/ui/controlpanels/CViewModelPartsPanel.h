#ifndef CONTROLPANELS_CVIEWMODELPARTSPANEL_H
#define CONTROLPANELS_CVIEWMODELPARTSPANEL_H

#include "CBaseControlPanel.h"

class wxListBox;
class wxCheckBox;
class wxChoice;
class wxSpinCtrl;
class wxSpinCtrlDouble;
class wxSpinDoubleEvent;
class wxStaticText;
class wxButton;
class CStudioModelEntity;

namespace hlmv
{
/**
*	"Client" tab: what the game sets up in client.dll code instead of game data, from <model>_client.json (next to the
*	model, or client/ next to the viewer). View model parts: the extra models the game draws with some view models
*	(client.dll ViewModelParts); the user picks each part's game state, sequence, skin, body and frame rate, adds or
*	removes parts. Bodypart UV scroll: the per-bodypart texture scroll speeds weapons set when deployed.
*	Save JSON writes both.
*/
class CViewModelPartsPanel final : public CBaseControlPanel
{
public:
	CViewModelPartsPanel( wxWindow* pParent, CModelViewerApp* const pHLMV );
	~CViewModelPartsPanel();

	void InitializeUI() override;

	void ViewUpdated() override;

private:
	CStudioModelEntity* GetEntity() const;

	int GetSelectedPart() const;

	void RefreshPartList( int iSelect );

	void UpdatePartControls();

	void UpdateInfo();

	//Bodypart UV scroll: fills the bodypart list from the main model, then the speed controls.
	void RefreshScrollBodyParts();
	void UpdateScrollControls();
	void OnScrollBodyPartChanged( wxCommandEvent& event );
	void OnScrollSpeedChanged( wxSpinEvent& event );

	//The user changed a record field: the part leaves its named state.
	void OnFieldChanged();

	void OnPartSelected( wxCommandEvent& event );
	void OnEnabledChanged( wxCommandEvent& event );
	void OnStateChanged( wxCommandEvent& event );
	void OnSequenceChanged( wxCommandEvent& event );
	void OnSkinChanged( wxCommandEvent& event );
	void OnBodyChanged( wxSpinEvent& event );
	void OnFrameChanged( wxSpinDoubleEvent& event );
	void OnFrameRateChanged( wxSpinDoubleEvent& event );
	void OnRestart( wxCommandEvent& event );
	void OnAdd( wxCommandEvent& event );
	void OnRemove( wxCommandEvent& event );
	void OnReload( wxCommandEvent& event );
	void OnSave( wxCommandEvent& event );

private:
	wxListBox* m_pParts;
	wxButton* m_pAdd;
	wxButton* m_pRemove;

	wxCheckBox* m_pEnabled;
	wxChoice* m_pState;
	wxChoice* m_pSequence;
	wxChoice* m_pSkin;

	wxSpinCtrl* m_pBody;
	wxSpinCtrlDouble* m_pFrame;
	wxSpinCtrlDouble* m_pFrameRate;
	wxButton* m_pRestart;
	wxStaticText* m_pCurrentFrame;

	wxStaticText* m_pConfigFile;
	wxStaticText* m_pWeapon;
	wxStaticText* m_pNote;
	wxButton* m_pReload;
	wxButton* m_pSave;

	wxChoice* m_pScrollBodyPart;
	wxSpinCtrl* m_pScrollU;
	wxSpinCtrl* m_pScrollV;
	wxStaticText* m_pScrollInfo;

	bool m_bUpdating = false;	//Set while the controls are filled in, so their events are ignored.

private:
	CViewModelPartsPanel( const CViewModelPartsPanel& ) = delete;
	CViewModelPartsPanel& operator=( const CViewModelPartsPanel& ) = delete;
};
}

#endif //CONTROLPANELS_CVIEWMODELPARTSPANEL_H
