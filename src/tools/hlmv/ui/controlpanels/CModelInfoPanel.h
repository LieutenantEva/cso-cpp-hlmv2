#ifndef CONTROLPANELS_CMODELINFOPANEL_H
#define CONTROLPANELS_CMODELINFOPANEL_H

#include "CBaseControlPanel.h"

class wxTextCtrl;

namespace hlmv
{
/**
*	CSO "Model Info" tab: what the viewer found for the model: where it came from, its studio version, and the client
*	data (<model>.client.json) with what it sets up. Read only; File > Reload Model reads everything again.
*/
class CModelInfoPanel final : public CBaseControlPanel
{
public:
	CModelInfoPanel( wxWindow* pParent, CModelViewerApp* const pHLMV );
	~CModelInfoPanel();

	void InitializeUI() override;

private:
	wxTextCtrl* m_pInfo;

private:
	CModelInfoPanel( const CModelInfoPanel& ) = delete;
	CModelInfoPanel& operator=( const CModelInfoPanel& ) = delete;
};
}

#endif //CONTROLPANELS_CMODELINFOPANEL_H
