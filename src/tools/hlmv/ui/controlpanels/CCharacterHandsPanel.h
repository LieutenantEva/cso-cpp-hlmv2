#ifndef CONTROLPANELS_CCHARACTERHANDSPANEL_H
#define CONTROLPANELS_CCHARACTERHANDSPANEL_H

#include <vector>

#include "CBaseControlPanel.h"

class wxListBox;
class wxStaticText;
class wxTextCtrl;
class wxButton;
class CStudioModelEntity;

namespace hlmv
{
/**
*	"Hands" tab: the character or tattoo whose hand textures (gfx/tattoo/<resource>_<type>.tga) replace the view
*	model's hand textures, as the game does for the player's character. The list comes from the shared
*	data/csomv/character_hands.json or the game tables; the choice stays when another model is loaded.
*/
class CCharacterHandsPanel final : public CBaseControlPanel
{
public:
	CCharacterHandsPanel( wxWindow* pParent, CModelViewerApp* const pHLMV );
	~CCharacterHandsPanel();

	void InitializeUI() override;

private:
	CStudioModelEntity* GetEntity() const;

	void RefreshList();
	void UpdateInfo();

	void OnFilterChanged( wxCommandEvent& event );
	void OnEntrySelected( wxCommandEvent& event );
	void OnReload( wxCommandEvent& event );

private:
	wxTextCtrl* m_pFilter;
	wxListBox* m_pEntries;
	wxStaticText* m_pTableFile;
	wxTextCtrl* m_pMatches;
	wxButton* m_pReload;

	std::vector<int> m_ListEntries;	//List row -> table entry, -1 = none.

	bool m_bUpdating = false;

private:
	CCharacterHandsPanel( const CCharacterHandsPanel& ) = delete;
	CCharacterHandsPanel& operator=( const CCharacterHandsPanel& ) = delete;
};
}

#endif //CONTROLPANELS_CCHARACTERHANDSPANEL_H
