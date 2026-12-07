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
*	<model>_weaponpaint.json next to the model or in weaponpaint/ next to the viewer). Picking one draws its images
*	instead of the model textures it lists.
*/
class CWeaponPaintPanel final : public CBaseControlPanel
{
public:
	CWeaponPaintPanel( wxWindow* pParent, CModelViewerApp* const pHLMV );
	~CWeaponPaintPanel();

	void InitializeUI() override;

private:
	CStudioModelEntity* GetEntity() const;

	void RefreshList();
	void UpdateInfo();

	void OnPaintSelected( wxCommandEvent& event );
	void OnReload( wxCommandEvent& event );

private:
	wxListBox* m_pPaints;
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
