#include <filesystem>

#include <wx/sizer.h>
#include <wx/gbsizer.h>
#include <wx/listbox.h>
#include <wx/checkbox.h>
#include <wx/choice.h>
#include <wx/spinctrl.h>
#include <wx/stattext.h>
#include <wx/button.h>
#include <wx/filedlg.h>
#include <wx/msgdlg.h>

#include "shared/studiomodel/CStudioModel.h"
#include "game/entity/CStudioModelEntity.h"

#include "../CModelViewerApp.h"
#include "../../CHLMVState.h"

#include "CViewModelPartsPanel.h"

namespace hlmv
{
namespace
{
const int CHOICE_WIDTH = 170;
}

CViewModelPartsPanel::CViewModelPartsPanel( wxWindow* pParent, CModelViewerApp* const pHLMV )
	: CBaseControlPanel( pParent, "ViewModel Parts", pHLMV )
{
	wxWindow* const pElemParent = GetElementParent();

	m_pParts = new wxListBox( pElemParent, wxID_ANY, wxDefaultPosition, wxSize( 230, 80 ) );
	m_pParts->Bind( wxEVT_LISTBOX, &CViewModelPartsPanel::OnPartSelected, this );

	m_pAdd = new wxButton( pElemParent, wxID_ANY, "Add Part..." );
	m_pAdd->Bind( wxEVT_BUTTON, &CViewModelPartsPanel::OnAdd, this );

	m_pRemove = new wxButton( pElemParent, wxID_ANY, "Remove" );
	m_pRemove->Bind( wxEVT_BUTTON, &CViewModelPartsPanel::OnRemove, this );

	m_pEnabled = new wxCheckBox( pElemParent, wxID_ANY, "Show part" );
	m_pEnabled->Bind( wxEVT_CHECKBOX, &CViewModelPartsPanel::OnEnabledChanged, this );

	m_pState = new wxChoice( pElemParent, wxID_ANY, wxDefaultPosition, wxSize( CHOICE_WIDTH, wxDefaultSize.GetY() ) );
	m_pState->Bind( wxEVT_CHOICE, &CViewModelPartsPanel::OnStateChanged, this );

	m_pSequence = new wxChoice( pElemParent, wxID_ANY, wxDefaultPosition, wxSize( CHOICE_WIDTH, wxDefaultSize.GetY() ) );
	m_pSequence->Bind( wxEVT_CHOICE, &CViewModelPartsPanel::OnSequenceChanged, this );

	m_pSkin = new wxChoice( pElemParent, wxID_ANY, wxDefaultPosition, wxSize( CHOICE_WIDTH, wxDefaultSize.GetY() ) );
	m_pSkin->Bind( wxEVT_CHOICE, &CViewModelPartsPanel::OnSkinChanged, this );

	m_pBody = new wxSpinCtrl( pElemParent, wxID_ANY, wxEmptyString, wxDefaultPosition, wxSize( 80, wxDefaultSize.GetY() ),
		wxSP_ARROW_KEYS, 0, 255, 0 );
	m_pBody->Bind( wxEVT_SPINCTRL, &CViewModelPartsPanel::OnBodyChanged, this );

	m_pFrame = new wxSpinCtrlDouble( pElemParent, wxID_ANY, wxEmptyString, wxDefaultPosition, wxSize( 80, wxDefaultSize.GetY() ),
		wxSP_ARROW_KEYS, 0, 1000, 0, 1 );
	m_pFrame->Bind( wxEVT_SPINCTRLDOUBLE, &CViewModelPartsPanel::OnFrameChanged, this );

	m_pFrameRate = new wxSpinCtrlDouble( pElemParent, wxID_ANY, wxEmptyString, wxDefaultPosition, wxSize( 80, wxDefaultSize.GetY() ),
		wxSP_ARROW_KEYS, 0, 10, 1, 0.1 );
	m_pFrameRate->SetDigits( 2 );
	m_pFrameRate->Bind( wxEVT_SPINCTRLDOUBLE, &CViewModelPartsPanel::OnFrameRateChanged, this );

	m_pRestart = new wxButton( pElemParent, wxID_ANY, "Restart" );
	m_pRestart->Bind( wxEVT_BUTTON, &CViewModelPartsPanel::OnRestart, this );

	m_pCurrentFrame = new wxStaticText( pElemParent, wxID_ANY, "Frame: -", wxDefaultPosition, wxSize( 130, wxDefaultSize.GetY() ) );

	m_pConfigFile = new wxStaticText( pElemParent, wxID_ANY, "Config: none", wxDefaultPosition, wxSize( 380, wxDefaultSize.GetY() ),
		wxST_ELLIPSIZE_MIDDLE );
	m_pWeapon = new wxStaticText( pElemParent, wxID_ANY, wxEmptyString, wxDefaultPosition, wxSize( 380, wxDefaultSize.GetY() ),
		wxST_ELLIPSIZE_END );
	m_pNote = new wxStaticText( pElemParent, wxID_ANY, wxEmptyString, wxDefaultPosition, wxSize( 380, 48 ) );

	m_pReload = new wxButton( pElemParent, wxID_ANY, "Reload" );
	m_pReload->Bind( wxEVT_BUTTON, &CViewModelPartsPanel::OnReload, this );

	m_pSave = new wxButton( pElemParent, wxID_ANY, "Save JSON..." );
	m_pSave->Bind( wxEVT_BUTTON, &CViewModelPartsPanel::OnSave, this );

	//Layout
	auto sizer = new wxBoxSizer( wxHORIZONTAL );

	{
		auto listSizer = new wxGridBagSizer( 2, 2 );

		listSizer->Add( m_pParts, wxGBPosition( 0, 0 ), wxGBSpan( 1, 2 ), wxEXPAND );
		listSizer->Add( m_pAdd, wxGBPosition( 1, 0 ), wxDefaultSpan, wxEXPAND );
		listSizer->Add( m_pRemove, wxGBPosition( 1, 1 ), wxDefaultSpan, wxEXPAND );

		sizer->Add( listSizer );
	}

	sizer->AddSpacer( 10 );

	{
		auto recordSizer = new wxGridBagSizer( 2, 4 );

		int iRow = 0;

		recordSizer->Add( m_pEnabled, wxGBPosition( iRow++, 0 ), wxGBSpan( 1, 2 ), wxALIGN_CENTER_VERTICAL );

		recordSizer->Add( new wxStaticText( pElemParent, wxID_ANY, "State:" ), wxGBPosition( iRow, 0 ), wxDefaultSpan, wxALIGN_CENTER_VERTICAL );
		recordSizer->Add( m_pState, wxGBPosition( iRow++, 1 ), wxDefaultSpan, wxEXPAND );

		recordSizer->Add( new wxStaticText( pElemParent, wxID_ANY, "Sequence:" ), wxGBPosition( iRow, 0 ), wxDefaultSpan, wxALIGN_CENTER_VERTICAL );
		recordSizer->Add( m_pSequence, wxGBPosition( iRow++, 1 ), wxDefaultSpan, wxEXPAND );

		recordSizer->Add( new wxStaticText( pElemParent, wxID_ANY, "Skin:" ), wxGBPosition( iRow, 0 ), wxDefaultSpan, wxALIGN_CENTER_VERTICAL );
		recordSizer->Add( m_pSkin, wxGBPosition( iRow++, 1 ), wxDefaultSpan, wxEXPAND );

		iRow = 0;

		recordSizer->Add( new wxStaticText( pElemParent, wxID_ANY, "Body:" ), wxGBPosition( iRow, 2 ), wxDefaultSpan, wxALIGN_CENTER_VERTICAL );
		recordSizer->Add( m_pBody, wxGBPosition( iRow++, 3 ), wxDefaultSpan, wxEXPAND );

		recordSizer->Add( new wxStaticText( pElemParent, wxID_ANY, "Start frame:" ), wxGBPosition( iRow, 2 ), wxDefaultSpan, wxALIGN_CENTER_VERTICAL );
		recordSizer->Add( m_pFrame, wxGBPosition( iRow++, 3 ), wxDefaultSpan, wxEXPAND );

		recordSizer->Add( new wxStaticText( pElemParent, wxID_ANY, "Frame rate:" ), wxGBPosition( iRow, 2 ), wxDefaultSpan, wxALIGN_CENTER_VERTICAL );
		recordSizer->Add( m_pFrameRate, wxGBPosition( iRow++, 3 ), wxDefaultSpan, wxEXPAND );

		recordSizer->Add( m_pRestart, wxGBPosition( iRow, 2 ), wxDefaultSpan, wxEXPAND );
		recordSizer->Add( m_pCurrentFrame, wxGBPosition( iRow++, 3 ), wxDefaultSpan, wxALIGN_CENTER_VERTICAL );

		sizer->Add( recordSizer );
	}

	sizer->AddSpacer( 10 );

	{
		auto infoSizer = new wxGridBagSizer( 2, 4 );

		//Buttons first: the note below can take several lines.
		infoSizer->Add( m_pReload, wxGBPosition( 0, 0 ), wxDefaultSpan, wxEXPAND );
		infoSizer->Add( m_pSave, wxGBPosition( 0, 1 ), wxDefaultSpan, wxEXPAND );
		infoSizer->Add( m_pConfigFile, wxGBPosition( 1, 0 ), wxGBSpan( 1, 2 ), wxEXPAND );
		infoSizer->Add( m_pWeapon, wxGBPosition( 2, 0 ), wxGBSpan( 1, 2 ), wxEXPAND );
		infoSizer->Add( m_pNote, wxGBPosition( 3, 0 ), wxGBSpan( 1, 2 ), wxEXPAND );

		sizer->Add( infoSizer );
	}

	GetMainSizer()->Add( sizer );

	UpdatePartControls();
}

CViewModelPartsPanel::~CViewModelPartsPanel()
{
}

CStudioModelEntity* CViewModelPartsPanel::GetEntity() const
{
	return m_pHLMV->GetState()->GetEntity();
}

int CViewModelPartsPanel::GetSelectedPart() const
{
	auto pEntity = GetEntity();

	if( !pEntity )
		return -1;

	const int iSelection = m_pParts->GetSelection();

	if( iSelection == wxNOT_FOUND || static_cast<size_t>( iSelection ) >= pEntity->GetViewModelPartCount() )
		return -1;

	return iSelection;
}

void CViewModelPartsPanel::InitializeUI()
{
	RefreshPartList( 0 );
}

void CViewModelPartsPanel::RefreshPartList( int iSelect )
{
	m_bUpdating = true;

	m_pParts->Clear();

	if( auto pEntity = GetEntity() )
	{
		const auto& parts = pEntity->GetViewModelParts();

		for( const auto& part : parts )
		{
			m_pParts->Append( wxString::Format( "Slot %d: %s", part.iSlot,
				std::filesystem::u8path( part.modelName ).filename().u8string() ) );
		}

		if( !parts.empty() )
		{
			if( iSelect < 0 )
				iSelect = 0;
			else if( static_cast<size_t>( iSelect ) >= parts.size() )
				iSelect = static_cast<int>( parts.size() ) - 1;

			m_pParts->SetSelection( iSelect );
		}
	}

	m_bUpdating = false;

	UpdateInfo();
	UpdatePartControls();
}

void CViewModelPartsPanel::UpdateInfo()
{
	auto pEntity = GetEntity();

	if( !pEntity || pEntity->GetViewModelPartsFile().empty() )
	{
		m_pConfigFile->SetLabelText( "Config: none (looked for <model>_viewmodelparts.json, then viewmodelparts\\)" );
		m_pConfigFile->SetToolTip( wxEmptyString );
		m_pWeapon->SetLabelText( wxEmptyString );
		m_pWeapon->SetToolTip( wxEmptyString );
	}
	else
	{
		const wxString file = wxString::FromUTF8( pEntity->GetViewModelPartsFile() );
		m_pConfigFile->SetLabelText( "Config: " + file );
		m_pConfigFile->SetToolTip( file );

		wxString weapon;

		if( !pEntity->GetViewModelPartsWeapon().empty() )
			weapon = "Weapon: " + wxString::FromUTF8( pEntity->GetViewModelPartsWeapon() );

		if( !pEntity->GetViewModelPartsSource().empty() )
		{
			if( !weapon.empty() )
				weapon += "  |  ";
			weapon += "Source: " + wxString::FromUTF8( pEntity->GetViewModelPartsSource() );
		}

		m_pWeapon->SetLabelText( weapon );
		m_pWeapon->SetToolTip( weapon );
	}

	m_pSave->Enable( pEntity != nullptr && pEntity->GetViewModelPartCount() > 0 );
	m_pReload->Enable( pEntity != nullptr );
	m_pAdd->Enable( pEntity != nullptr );
}

void CViewModelPartsPanel::UpdatePartControls()
{
	m_bUpdating = true;

	const int iPart = GetSelectedPart();

	const bool bHasPart = iPart >= 0;

	for( wxWindow* pWindow : std::initializer_list<wxWindow*>{ m_pRemove, m_pEnabled, m_pState, m_pSequence, m_pSkin, m_pBody,
		m_pFrame, m_pFrameRate, m_pRestart } )
	{
		pWindow->Enable( bHasPart );
	}

	m_pState->Clear();
	m_pSequence->Clear();
	m_pSkin->Clear();

	if( !bHasPart )
	{
		m_pEnabled->SetValue( false );
		m_pBody->SetValue( 0 );
		m_pFrame->SetValue( 0 );
		m_pFrameRate->SetValue( 1 );
		m_pCurrentFrame->SetLabelText( "Frame: -" );
		m_pNote->SetLabelText( wxEmptyString );
		m_bUpdating = false;
		return;
	}

	const auto& part = GetEntity()->GetViewModelParts()[ iPart ];

	const studiohdr_t* const pHdr = part.pModel->GetStudioHeader();
	const studiohdr_t* const pTexHdr = part.pModel->GetTextureHeader();

	m_pEnabled->SetValue( part.bEnabled );

	//States: the named game states, then "Custom" for anything else.
	for( const auto& state : part.states )
		m_pState->Append( wxString::FromUTF8( state.name ) );

	m_pState->Append( "Custom" );
	m_pState->SetSelection( part.iState >= 0 ? part.iState : static_cast<int>( part.states.size() ) );

	m_pSequence->Append( "(follow main model)" );

	for( int i = 0; i < pHdr->numseq; ++i )
		m_pSequence->Append( wxString::Format( "%d: %s", i, pHdr->GetSequence( i )->label ) );

	m_pSequence->SetSelection( part.current.iSequence < 0 ? 0 : std::min( part.current.iSequence, pHdr->numseq - 1 ) + 1 );

	m_pSkin->Append( "(main model's skin)" );

	const int iNumSkins = pTexHdr ? pTexHdr->numskinfamilies : 0;

	for( int i = 0; i < iNumSkins; ++i )
		m_pSkin->Append( wxString::Format( "Skin %d", i ) );

	if( part.current.iSkin < 0 )
		m_pSkin->SetSelection( 0 );
	else if( part.current.iSkin < iNumSkins )
		m_pSkin->SetSelection( part.current.iSkin + 1 );
	else
		m_pSkin->SetSelection( wxNOT_FOUND );

	m_pBody->SetValue( part.current.iBodygroup );
	m_pFrame->SetValue( part.current.flFrame );
	m_pFrameRate->SetValue( part.current.flFrameRate );

	//Notes: the part's, then the state's (what the client code does in that state).
	wxString note = wxString::FromUTF8( part.note );

	if( part.iState >= 0 && !part.states[ part.iState ].note.empty() )
	{
		if( !note.empty() )
			note += "\n";
		note += wxString::FromUTF8( part.states[ part.iState ].note );
	}

	m_pNote->SetLabelText( note );
	m_pNote->Wrap( 380 );

	m_bUpdating = false;
}

void CViewModelPartsPanel::ViewUpdated()
{
	const int iPart = GetSelectedPart();

	if( iPart < 0 || !IsShownOnScreen() )
		return;

	auto pEntity = GetEntity();

	int iSequence = 0;
	const float flFrame = pEntity->GetViewModelPartFrame( iPart, iSequence );

	const studiohdr_t* const pHdr = pEntity->GetViewModelParts()[ iPart ].pModel->GetStudioHeader();

	const int iNumFrames = pHdr->numseq > 0 ? pHdr->GetSequence( iSequence )->numframes : 0;

	m_pCurrentFrame->SetLabelText( wxString::Format( "Frame: %.1f / %d", flFrame, std::max( 0, iNumFrames - 1 ) ) );
}

void CViewModelPartsPanel::OnFieldChanged()
{
	const int iPart = GetSelectedPart();

	if( iPart < 0 )
		return;

	auto& part = GetEntity()->GetViewModelParts()[ iPart ];

	part.iState = -1;
	GetEntity()->RestartViewModelPart( iPart );

	m_bUpdating = true;
	m_pState->SetSelection( static_cast<int>( part.states.size() ) );
	m_bUpdating = false;
}

void CViewModelPartsPanel::OnPartSelected( wxCommandEvent& event )
{
	if( m_bUpdating )
		return;

	UpdatePartControls();
}

void CViewModelPartsPanel::OnEnabledChanged( wxCommandEvent& event )
{
	if( m_bUpdating )
		return;

	if( const int iPart = GetSelectedPart(); iPart >= 0 )
		GetEntity()->GetViewModelParts()[ iPart ].bEnabled = m_pEnabled->GetValue();
}

void CViewModelPartsPanel::OnStateChanged( wxCommandEvent& event )
{
	if( m_bUpdating )
		return;

	const int iPart = GetSelectedPart();

	if( iPart < 0 )
		return;

	const auto& part = GetEntity()->GetViewModelParts()[ iPart ];

	const int iSelection = m_pState->GetSelection();

	//"Custom" keeps the current values.
	GetEntity()->SetViewModelPartState( iPart, iSelection >= 0 && static_cast<size_t>( iSelection ) < part.states.size() ? iSelection : -1 );

	UpdatePartControls();
}

void CViewModelPartsPanel::OnSequenceChanged( wxCommandEvent& event )
{
	if( m_bUpdating )
		return;

	if( const int iPart = GetSelectedPart(); iPart >= 0 )
	{
		GetEntity()->GetViewModelParts()[ iPart ].current.iSequence = m_pSequence->GetSelection() - 1;
		OnFieldChanged();
	}
}

void CViewModelPartsPanel::OnSkinChanged( wxCommandEvent& event )
{
	if( m_bUpdating )
		return;

	if( const int iPart = GetSelectedPart(); iPart >= 0 )
	{
		GetEntity()->GetViewModelParts()[ iPart ].current.iSkin = m_pSkin->GetSelection() - 1;
		OnFieldChanged();
	}
}

void CViewModelPartsPanel::OnBodyChanged( wxSpinEvent& event )
{
	if( m_bUpdating )
		return;

	if( const int iPart = GetSelectedPart(); iPart >= 0 )
	{
		GetEntity()->GetViewModelParts()[ iPart ].current.iBodygroup = m_pBody->GetValue();
		OnFieldChanged();
	}
}

void CViewModelPartsPanel::OnFrameChanged( wxSpinDoubleEvent& event )
{
	if( m_bUpdating )
		return;

	if( const int iPart = GetSelectedPart(); iPart >= 0 )
	{
		GetEntity()->GetViewModelParts()[ iPart ].current.flFrame = static_cast<float>( m_pFrame->GetValue() );
		OnFieldChanged();
	}
}

void CViewModelPartsPanel::OnFrameRateChanged( wxSpinDoubleEvent& event )
{
	if( m_bUpdating )
		return;

	if( const int iPart = GetSelectedPart(); iPart >= 0 )
	{
		GetEntity()->GetViewModelParts()[ iPart ].current.flFrameRate = static_cast<float>( m_pFrameRate->GetValue() );
		OnFieldChanged();
	}
}

void CViewModelPartsPanel::OnRestart( wxCommandEvent& event )
{
	if( const int iPart = GetSelectedPart(); iPart >= 0 )
		GetEntity()->RestartViewModelPart( iPart );
}

void CViewModelPartsPanel::OnAdd( wxCommandEvent& event )
{
	auto pEntity = GetEntity();

	if( !pEntity || !pEntity->GetModel() )
		return;

	const auto modelDir = std::filesystem::u8path( pEntity->GetModel()->GetFileName() ).parent_path();

	wxFileDialog dlg( this, "Add view model part", wxString::FromUTF8( modelDir.u8string() ), wxEmptyString,
		"Half-Life Models (*.mdl)|*.mdl", wxFD_OPEN | wxFD_FILE_MUST_EXIST );

	if( dlg.ShowModal() != wxID_OK )
		return;

	if( !pEntity->AddViewModelPart( dlg.GetPath().ToUTF8().data() ) )
	{
		wxMessageBox( "Could not load the model as a view model part.", "ViewModel Parts", wxOK | wxICON_ERROR, this );
		return;
	}

	RefreshPartList( static_cast<int>( pEntity->GetViewModelPartCount() ) - 1 );
}

void CViewModelPartsPanel::OnRemove( wxCommandEvent& event )
{
	const int iPart = GetSelectedPart();

	if( iPart < 0 )
		return;

	GetEntity()->RemoveViewModelPart( iPart );

	RefreshPartList( iPart );
}

void CViewModelPartsPanel::OnReload( wxCommandEvent& event )
{
	if( auto pEntity = GetEntity() )
	{
		pEntity->ReloadViewModelParts();
		RefreshPartList( m_pParts->GetSelection() );
	}
}

void CViewModelPartsPanel::OnSave( wxCommandEvent& event )
{
	auto pEntity = GetEntity();

	if( !pEntity )
		return;

	const auto defaultPath = std::filesystem::u8path( pEntity->GetDefaultViewModelPartsFile() );

	wxFileDialog dlg( this, "Save view model parts", wxString::FromUTF8( defaultPath.parent_path().u8string() ),
		wxString::FromUTF8( defaultPath.filename().u8string() ), "View model parts (*_viewmodelparts.json)|*.json",
		wxFD_SAVE | wxFD_OVERWRITE_PROMPT );

	if( dlg.ShowModal() != wxID_OK )
		return;

	std::string error;

	if( !pEntity->SaveViewModelParts( dlg.GetPath().ToUTF8().data(), &error ) )
	{
		wxMessageBox( "Could not save the view model parts: " + wxString::FromUTF8( error ), "ViewModel Parts", wxOK | wxICON_ERROR, this );
		return;
	}

	//The viewer loads <model>_viewmodelparts.json next to the model first, so a save there becomes the config.
	std::error_code errorCode;

	if( std::filesystem::equivalent( std::filesystem::u8path( dlg.GetPath().ToUTF8().data() ), defaultPath, errorCode ) )
	{
		pEntity->ReloadViewModelParts();
		RefreshPartList( m_pParts->GetSelection() );
	}
}
}
