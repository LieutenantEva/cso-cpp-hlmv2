#ifndef CONTROLPANELS_CWEAPONPAINTPANEL_H
#define CONTROLPANELS_CWEAPONPAINTPANEL_H

#include "CBaseControlPanel.h"

class wxListBox;
class wxStaticText;
class wxTextCtrl;
class wxButton;
class CStudioModelEntity;

namespace hlmv
{
/**
*	"Weapon Paint" tab: the paints the game can put on this model (resource/WeaponPaint/WeaponPaint_Texture.csv, from
*	<model>.weaponpaint.json next to the model or in data/csomv/weaponpaints/). Picking one draws its images
*	instead of the model textures it lists. The Misc tab's weapon leads: the list holds the paints of the skin model
*	it uses (else the model's) that the weapon may take (WeaponPaint_ItemID.csv for the generic paints).
*/
class CWeaponPaintPanel final : public CBaseControlPanel
{
public:
	CWeaponPaintPanel( wxWindow* pParent, CModelViewerApp* const pHLMV );
	~CWeaponPaintPanel();

	void InitializeUI() override;

	/**
	*	The list follows the Misc tab's weapon (and skin model): refilled each time the tab is shown.
	*/
	void PanelActivated() override;

private:
	CStudioModelEntity* GetEntity() const;

	void RefreshList();
	void UpdateInfo();

	void OnPaintSelected( wxCommandEvent& event );
	void OnReload( wxCommandEvent& event );

private:
	wxListBox* m_pPaints;
	wxStaticText* m_pFilter;
	wxStaticText* m_pConfigFile;
	wxTextCtrl* m_pTextures;
	wxButton* m_pReload;

	bool m_bUpdating = false;

private:
	CWeaponPaintPanel( const CWeaponPaintPanel& ) = delete;
	CWeaponPaintPanel& operator=( const CWeaponPaintPanel& ) = delete;
};
}

#endif //CONTROLPANELS_CWEAPONPAINTPANEL_H
