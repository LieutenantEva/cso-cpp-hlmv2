#include <cstring>

#include <wx/sizer.h>
#include <wx/gbsizer.h>
#include <wx/arrstr.h>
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
		"cl_righthand -1 (guns left, knives right) shows as checked: knives are not told apart yet." );
	m_pLeftHandView->Bind( wxEVT_CHECKBOX, &CMiscPanel::OnLeftHandViewChanged, this );

	auto sizer = new wxGridBagSizer( 4, 4 );

	int iRow = 0;

	sizer->Add( new wxStaticText( pElemParent, wxID_ANY, "Bone scaling:" ), wxGBPosition( iRow, 0 ), wxDefaultSpan, wxALIGN_CENTER_VERTICAL );
	sizer->Add( m_pBoneScaling, wxGBPosition( iRow++, 1 ), wxDefaultSpan, wxEXPAND );

	sizer->Add( m_pLeftHandView, wxGBPosition( iRow++, 0 ), wxGBSpan( 1, 2 ), wxALIGN_CENTER_VERTICAL );

	GetMainSizer()->Add( sizer, wxSizerFlags().Border() );

	//Filled per model from the client json's "variables".
	m_pFireStateSizer = new wxFlexGridSizer( 2, 4, 4 );
	GetMainSizer()->Add( m_pFireStateSizer, wxSizerFlags().Border() );

	UpdateLeftHandView();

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
	UpdateFireState();
}

void CMiscPanel::UpdateFireState()
{
	m_pFireStateSizer->Clear( true );

	wxWindow* const pElemParent = GetElementParent();

	auto pEntity = m_pHLMV->GetState()->GetEntity();

	bool bAny = false;

	if( pEntity )
	{
		const auto& variables = pEntity->GetClientVariables();

		for( size_t uiVariable = 0; uiVariable < variables.size(); ++uiVariable )
		{
			const auto& variable = variables[ uiVariable ];

			//Rolled per shot or nothing to pick: not settable.
			if( variable.bRandom || variable.values.empty() )
				continue;

			if( !bAny )
			{
				m_pFireStateSizer->Add( new wxStaticText( pElemParent, wxID_ANY, "Fire state (client data):" ) );
				m_pFireStateSizer->AddSpacer( 0 );
				bAny = true;
			}

			wxArrayString choices;
			choices.Add( variable.bySequence.empty()
				? wxString::Format( "Auto (%s)", wxString::FromUTF8( variable.defaultValue.ToString() ) )
				: wxString::Format( "Auto (by sequence, else %s)", wxString::FromUTF8( variable.defaultValue.ToString() ) ) );

			for( const auto& choice : variable.values )
			{
				const std::string value = choice.value.ToString();
				choices.Add( wxString::FromUTF8( choice.label.empty() ? value : choice.label + " (" + value + ")" ) );
			}

			auto pChoice = new wxChoice( pElemParent, wxID_ANY, wxDefaultPosition, wxDefaultSize, choices );
			pChoice->SetSelection( variable.iPicked + 1 );

			if( !variable.note.empty() )
				pChoice->SetToolTip( wxString::FromUTF8( variable.note ) );

			pChoice->Bind( wxEVT_CHOICE, [ this, uiVariable, pChoice ]( wxCommandEvent& )
			{
				if( auto pEntity = m_pHLMV->GetState()->GetEntity(); pEntity )
					pEntity->SetClientVariablePick( uiVariable, pChoice->GetSelection() - 1 );
			} );

			m_pFireStateSizer->Add( new wxStaticText( pElemParent, wxID_ANY, wxString::FromUTF8( variable.name ) + ":" ), wxSizerFlags().CenterVertical() );
			m_pFireStateSizer->Add( pChoice );
		}
	}

	GetMainSizer()->Layout();
	pElemParent->Layout();
}

void CMiscPanel::UpdateLeftHandView()
{
	//Checked shows the effective hand: anything but a mirrored (right handed) model is the left hand.
	const bool bLeft = !m_pHLMV->GetState()->IsModelFlipped();

	if( m_pLeftHandView->GetValue() != bLeft )
		m_pLeftHandView->SetValue( bLeft );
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
}
}
