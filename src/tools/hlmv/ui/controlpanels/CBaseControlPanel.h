#ifndef CONTROLPANELS_CBASECONTROLPANEL_H
#define CONTROLPANELS_CBASECONTROLPANEL_H

#include "../wxHLMV.h"

#include <wx/scrolwin.h>
#include <wx/sizer.h>

#include "../MouseOpFlag.h"

namespace studiomdl
{
class IStudioModelRenderer;
struct CModelRenderInfo;
}

namespace hlmv
{
class CModelViewerApp;

class CBaseControlPanel : public wxScrolledWindow
{
public:
	virtual ~CBaseControlPanel();

	/**
	*	Unique name of the panel, saved in the settings as the last shown panel.
	*/
	const wxString& GetPanelName() const { return m_szName; }

	/**
	*	Text of the panel's tab: its name unless set otherwise (the CSO Textures panel's tab reads "Textures").
	*/
	const wxString& GetTabLabel() const { return m_szTabLabel.empty() ? m_szName : m_szTabLabel; }

	const CModelViewerApp* GetHLMV() const { return m_pHLMV; }
	CModelViewerApp* GetHLMV() { return m_pHLMV; }

	/**
	*	Returns a bit vector containing all of the allowed mouse operations.
	*	Implemented as a virtual to allow for dynamic changes to the allowed operations.
	*/
	virtual MouseOpFlags_t GetAllowedMouseOperations() const { return MOUSEOPF_ALL; }

	virtual void InitializeUI() {}

	//Called right before the 3D view is updated.
	virtual void ViewPreUpdate() {}

	virtual void OnPostDraw( studiomdl::IStudioModelRenderer& renderer, const studiomdl::CModelRenderInfo& info ) {}

	//Called every time the 3D view is updated.
	virtual void ViewUpdated() {}

	//Called when the panel becomes the active panel.
	virtual void PanelActivated() {}

	//Called when the panel is no longer the active panel.
	virtual void PanelDeactivated() {}

protected:
	CBaseControlPanel( wxWindow* pParent, const wxString& szName, CModelViewerApp* const pHLMV );

	/**
	*	Gets the window to use as the direct parent for child elements.
	*/
	wxWindow* GetElementParent() { return this; }

	/**
	*	Gets the main sizer to add elements to.
	*/
	wxSizer* GetMainSizer() { return m_pMainSizer; }

	void SetTabLabel( const wxString& szLabel ) { m_szTabLabel = szLabel; }

	/**
	*	Gives a number control a fixed minimum width. Spin controls size themselves to fit the longest number in their range,
	*	which for a range of +-DBL_MAX is over 300 digits and makes the whole page scroll sideways.
	*	@param iWidth Width at 100% display scaling; scaled to the control's display.
	*/
	static void SetNumberControlWidth( wxWindow* pControl, const int iWidth = 120 )
	{
		pControl->SetMinSize( wxSize( pControl->FromDIP( iWidth ), wxDefaultCoord ) );
	}

protected:
	CModelViewerApp* const m_pHLMV;

private:
	const wxString m_szName;
	wxString m_szTabLabel;

	wxBoxSizer* m_pMainSizer;

private:
	CBaseControlPanel( const CBaseControlPanel& ) = delete;
	CBaseControlPanel& operator=( const CBaseControlPanel& ) = delete;
};
}

#endif //CONTROLPANELS_CBASECONTROLPANEL_H