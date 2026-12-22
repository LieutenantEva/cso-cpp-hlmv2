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

//cl_righthand -1 to 1, item index = value + 1.
const wxString HAND_VIEW_ORIENTATIONS[] =
{
	"-1: Default",
	"0: Left",
	"1: Right"
};

const int HAND_VIEW_MIN = -1;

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

	m_pHandView = new wxChoice( pElemParent, wxID_ANY, wxDefaultPosition, wxDefaultSize, WXSIZEOF( HAND_VIEW_ORIENTATIONS ), HAND_VIEW_ORIENTATIONS );
	m_pHandView->SetToolTip(
		"The game's cl_righthand. CSO gun models are made left handed, melee weapon models right handed\n"
		"(melee: the Weapon State tab's In-game weapon has Item.csv Category 11).\n"
		"-1: guns left, knife right, every model as stored.\n"
		"0: every weapon left, melee weapons mirrored.\n"
		"1: every weapon right, guns mirrored, as CSO draws its weapons.\n"
		"A mirrored model is drawn without backface culling, as the game does." );
	m_pHandView->Bind( wxEVT_CHOICE, &CMiscPanel::OnHandViewChanged, this );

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

	sizer->Add( new wxStaticText( pElemParent, wxID_ANY, "Hand-view orientation:" ), wxGBPosition( iRow, 0 ), wxDefaultSpan, wxALIGN_CENTER_VERTICAL );
	sizer->Add( m_pHandView, wxGBPosition( iRow++, 1 ), wxDefaultSpan, wxEXPAND );
	sizer->Add( m_pGunSmoke, wxGBPosition( iRow++, 0 ), wxGBSpan( 1, 2 ), wxALIGN_CENTER_VERTICAL );

	GetMainSizer()->Add( sizer, wxSizerFlags().Border() );

	UpdateHandView();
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

	UpdateHandView();
	UpdateGunSmoke();
}

void CMiscPanel::UpdateHandView()
{
	//A value set from the console outside -1 to 1 shows as the nearest item.
	const int iHand = std::clamp( static_cast<int>( g_pCVar->GetCVarFloat( RIGHTHAND_CVAR ) ), HAND_VIEW_MIN,
		HAND_VIEW_MIN + static_cast<int>( WXSIZEOF( HAND_VIEW_ORIENTATIONS ) ) - 1 );
	const int iItem = iHand - HAND_VIEW_MIN;

	if( m_pHandView->GetSelection() != iItem )
		m_pHandView->SetSelection( iItem );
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

void CMiscPanel::OnHandViewChanged( wxCommandEvent& event )
{
	const int iItem = m_pHandView->GetSelection();

	if( iItem == wxNOT_FOUND )
		return;

	g_pCVar->Command( wxString::Format( "%s %d", RIGHTHAND_CVAR, iItem + HAND_VIEW_MIN ).c_str() );
}

void CMiscPanel::HandleCVar( cvar::CCVar& cvar, const char* pszOldValue, float flOldValue )
{
	if( strcmp( cvar.GetName(), RIGHTHAND_CVAR ) == 0 )
	{
		UpdateHandView();
	}
	else if( strcmp( cvar.GetName(), GUNSMOKE_CVAR ) == 0 )
	{
		UpdateGunSmoke();
	}
}
}
