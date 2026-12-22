#include <algorithm>
#include <cstring>

#include <wx/gbsizer.h>
#include <wx/checkbox.h>
#include <wx/choice.h>
#include <wx/stattext.h>

#include "shared/studiomodel/CStudioModel.h"
#include "game/entity/CStudioModelEntity.h"

#include "../CModelViewerApp.h"
#include "../../CHLMVState.h"

#include "CMiscPanel.h"

namespace hlmv
{
namespace
{
//Must match studiomdl::StudioAnimScaleMode
const wxString BONE_SCALING_MODES[] =
{
	"Default",
	"Player",
	"Shop"
};

const char* const RIGHTHAND_CVAR = "cl_righthand";
const char* const GUNSMOKE_CVAR = "gunsmoke";
}

CMiscPanel::CMiscPanel( wxWindow* pParent, CModelViewerApp* const pHLMV )
	: CBaseControlPanel( pParent, "Misc", pHLMV )
{
	wxWindow* const pElemParent = GetElementParent();

	m_pBoneScaling = new wxChoice( pElemParent, wxID_ANY, wxDefaultPosition, wxDefaultSize, WXSIZEOF( BONE_SCALING_MODES ), BONE_SCALING_MODES );
	m_pBoneScaling->SetSelection( 0 );
	m_pBoneScaling->SetToolTip(
		"Fixes broken poses in later sequences of CSO player models.\n"
		"Default: no fix, each bone's own scales.\n"
		"Player: fixed scales from sequence 198 on.\n"
		"Shop: fixed scales from sequence 14 on. Picked for -shop models." );
	m_pBoneScaling->Bind( wxEVT_CHOICE, &CMiscPanel::OnBoneScalingChanged, this );

	m_pLeftHandView = new wxCheckBox( pElemParent, wxID_ANY, "Left Hand View" );
	m_pLeftHandView->SetToolTip(
		"The game's cl_righthand (0 when checked, 1 when not). CSO models are made left handed:\n"
		"unchecked mirrors the model like the game's right handed view model, in both views and for every model,\n"
		"and draws it without backface culling, as the game does.\n"
		"Melee weapons (the Weapon State tab's In-game weapon has Item.csv Category 11) are made right handed\n"
		"and are never mirrored, as in game. cl_righthand -1 (guns left, knives right) shows as checked." );
	m_pLeftHandView->Bind( wxEVT_CHECKBOX, &CMiscPanel::OnLeftHandViewChanged, this );

	m_pGunSmoke = new wxCheckBox( pElemParent, wxID_ANY, "Gun Smoke" );
	m_pGunSmoke->SetToolTip(
		"The viewer's gunsmoke cvar, the game's client command \"gunsmoke\" (a toggle, off at every start).\n"
		"While on, the fire handlers make their smoke puffs at the muzzle events (\"smoke\" events of the model's data).\n"
		"Greyed when the model's data has no smoke." );
	m_pGunSmoke->Bind( wxEVT_CHECKBOX, &CMiscPanel::OnGunSmokeChanged, this );

	auto sizer = new wxGridBagSizer( 4, 4 );

	int iRow = 0;

	sizer->Add( new wxStaticText( pElemParent, wxID_ANY, "Bone scaling:" ), wxGBPosition( iRow, 0 ), wxDefaultSpan, wxALIGN_CENTER_VERTICAL );
	sizer->Add( m_pBoneScaling, wxGBPosition( iRow++, 1 ), wxDefaultSpan, wxEXPAND );

	sizer->Add( m_pLeftHandView, wxGBPosition( iRow++, 0 ), wxGBSpan( 1, 2 ), wxALIGN_CENTER_VERTICAL );
	sizer->Add( m_pGunSmoke, wxGBPosition( iRow++, 0 ), wxGBSpan( 1, 2 ), wxALIGN_CENTER_VERTICAL );

	GetMainSizer()->Add( sizer, wxSizerFlags().Border() );

	UpdateLeftHandView();
	UpdateGunSmoke();

	g_pCVar->InstallGlobalCVarHandler( this );
}

CMiscPanel::~CMiscPanel()
{
	g_pCVar->RemoveGlobalCVarHandler( this );
}

void CMiscPanel::InitializeUI()
{
	auto pEntity = m_pHLMV->GetState()->GetEntity();

	auto scaleMode = studiomdl::StudioAnimScaleMode::Default;

	if( pEntity )
	{
		//Shop previews are told apart by the file name: <name>-shop.mdl.
		const auto& fileName = pEntity->GetModel()->GetFileName();
		const size_t extension = fileName.rfind( '.' );
		const bool isShop = extension != std::string::npos && extension >= 5 && !_strnicmp( fileName.c_str() + extension - 5, "-shop", 5 );

		if( isShop )
			scaleMode = studiomdl::StudioAnimScaleMode::Shop;

		pEntity->SetAnimScaleMode( scaleMode );
	}

	m_pBoneScaling->SetSelection( static_cast<int>( scaleMode ) );
	m_pBoneScaling->Enable( pEntity != nullptr );

	UpdateLeftHandView();
	UpdateGunSmoke();
}

void CMiscPanel::UpdateLeftHandView()
{
	//Checked is the cvar's left hand (0 or -1): guns as stored. A melee weapon is right handed either way.
	const bool bLeft = g_pCVar->GetCVarFloat( RIGHTHAND_CVAR ) <= 0.0f;

	if( m_pLeftHandView->GetValue() != bLeft )
		m_pLeftHandView->SetValue( bLeft );
}

void CMiscPanel::UpdateGunSmoke()
{
	const bool bOn = g_pCVar->GetCVarFloat( GUNSMOKE_CVAR ) != 0.0f;

	if( m_pGunSmoke->GetValue() != bOn )
		m_pGunSmoke->SetValue( bOn );

	//Shown always, greyed when it changes nothing: no smoke, or only smoke made without the cvar (the cannon).
	auto pEntity = m_pHLMV->GetState()->GetEntity();
	bool bUsed = false;

	if( pEntity )
	{
		for( const auto& smoke : pEntity->GetClientSmokes() )
			bUsed = bUsed || smoke.bObeyCvar;
	}

	m_pGunSmoke->Enable( bUsed );
}

void CMiscPanel::OnGunSmokeChanged( wxCommandEvent& event )
{
	g_pCVar->Command( m_pGunSmoke->GetValue() ? "gunsmoke 1" : "gunsmoke 0" );
}

void CMiscPanel::OnBoneScalingChanged( wxCommandEvent& event )
{
	if( auto pEntity = m_pHLMV->GetState()->GetEntity(); pEntity )
	{
		pEntity->SetAnimScaleMode( static_cast<studiomdl::StudioAnimScaleMode>( m_pBoneScaling->GetSelection() ) );
	}
}

void CMiscPanel::OnLeftHandViewChanged( wxCommandEvent& event )
{
	g_pCVar->Command( m_pLeftHandView->GetValue() ? "cl_righthand 0" : "cl_righthand 1" );
}

void CMiscPanel::HandleCVar( cvar::CCVar& cvar, const char* pszOldValue, float flOldValue )
{
	if( strcmp( cvar.GetName(), RIGHTHAND_CVAR ) == 0 )
	{
		UpdateLeftHandView();
	}
	else if( strcmp( cvar.GetName(), GUNSMOKE_CVAR ) == 0 )
	{
		UpdateGunSmoke();
	}
}
}
