#ifndef CONTROLPANELS_CEFFECTSPANEL_H
#define CONTROLPANELS_CEFFECTSPANEL_H

#include "CBaseControlPanel.h"

class wxListCtrl;
class wxListEvent;
class wxTextCtrl;

namespace hlmv
{
/**
*	CSO "Events & Effects" tab: a read-only list of what the client and server data of the model, its parts and its attached
*	models play, in the order the viewer checks it, with the selected row's full text and note.
*/
class CEffectsPanel final : public CBaseControlPanel
{
public:
	CEffectsPanel( wxWindow* pParent, CModelViewerApp* const pHLMV );

	void InitializeUI() override;
	void PanelActivated() override;

private:
	void OnRowSelected( wxListEvent& event );

private:
	wxListCtrl* m_pList;
	wxTextCtrl* m_pNote;

private:
	CEffectsPanel( const CEffectsPanel& ) = delete;
	CEffectsPanel& operator=( const CEffectsPanel& ) = delete;
};
}

#endif //CONTROLPANELS_CEFFECTSPANEL_H
