#include <wx/sizer.h>
#include <wx/gbsizer.h>
#include <wx/listbox.h>
#include <wx/stattext.h>
#include <wx/textctrl.h>
#include <wx/button.h>

#include "shared/studiomodel/CStudioModel.h"
#include "game/entity/CStudioModelEntity.h"

#include "../CModelViewerApp.h"
#include "../../CHLMVState.h"

#include "CCharacterHandsPanel.h"

namespace hlmv
{
CCharacterHandsPanel::CCharacterHandsPanel( wxWindow* pParent, CModelViewerApp* const pHLMV )
	: CBaseControlPanel( pParent, "Hands", pHLMV )
{
	wxWindow* const pElemParent = GetElementParent();

	m_pFilter = new wxTextCtrl( pElemParent, wxID_ANY, wxEmptyString, wxDefaultPosition, wxSize( 340, wxDefaultSize.GetY() ) );
	m_pFilter->SetHint( "Filter" );
	m_pFilter->Bind( wxEVT_TEXT, &CCharacterHandsPanel::OnFilterChanged, this );

	m_pEntries = new wxListBox( pElemParent, wxID_ANY, wxDefaultPosition, wxSize( 340, 130 ) );
	m_pEntries->Bind( wxEVT_LISTBOX, &CCharacterHandsPanel::OnEntrySelected, this );

	m_pTableFile = new wxStaticText( pElemParent, wxID_ANY, "Table: none", wxDefaultPosition, wxSize( 480, wxDefaultSize.GetY() ),
		wxST_ELLIPSIZE_MIDDLE );

	m_pMatches = new wxTextCtrl( pElemParent, wxID_ANY, wxEmptyString, wxDefaultPosition, wxSize( 480, 110 ),
		wxTE_MULTILINE | wxTE_READONLY | wxTE_DONTWRAP );

	m_pReload = new wxButton( pElemParent, wxID_ANY, "Reload" );
	m_pReload->Bind( wxEVT_BUTTON, &CCharacterHandsPanel::OnReload, this );

	auto sizer = new wxBoxSizer( wxHORIZONTAL );

	{
		auto listSizer = new wxBoxSizer( wxVERTICAL );
		listSizer->Add( new wxStaticText( pElemParent, wxID_ANY, "Character or tattoo (id, gfx/tattoo name, available hands):" ) );
		listSizer->Add( m_pFilter, wxSizerFlags().Expand() );
		listSizer->Add( m_pEntries, wxSizerFlags().Expand() );
		sizer->Add( listSizer );
	}

	sizer->AddSpacer( 10 );

	{
		auto infoSizer = new wxGridBagSizer( 2, 4 );

		infoSizer->Add( m_pReload, wxGBPosition( 0, 0 ), wxDefaultSpan );
		infoSizer->Add( m_pTableFile, wxGBPosition( 1, 0 ), wxGBSpan( 1, 2 ), wxEXPAND );
		infoSizer->Add( new wxStaticText( pElemParent, wxID_ANY, "Hand textures of this model:" ), wxGBPosition( 2, 0 ), wxGBSpan( 1, 2 ) );
		infoSizer->Add( m_pMatches, wxGBPosition( 3, 0 ), wxGBSpan( 1, 2 ), wxEXPAND );

		sizer->Add( infoSizer );
	}

	GetMainSizer()->Add( sizer );
}

CCharacterHandsPanel::~CCharacterHandsPanel()
{
}

CStudioModelEntity* CCharacterHandsPanel::GetEntity() const
{
	return m_pHLMV->GetState()->GetEntity();
}

void CCharacterHandsPanel::InitializeUI()
{
	RefreshList();
}

void CCharacterHandsPanel::RefreshList()
{
	m_bUpdating = true;

	m_pEntries->Clear();
	m_ListEntries.clear();

	const auto& table = CStudioModelEntity::GetCharacterHandsTable();
	const wxString selected = wxString::FromUTF8( CStudioModelEntity::GetCharacterHands().c_str() ).Lower();
	const wxString filter = m_pFilter->GetValue().Lower();

	m_pEntries->Append( "None (model textures)" );
	m_ListEntries.push_back( -1 );

	int iSelection = 0;

	for( size_t i = 0; i < table.entries.size(); ++i )
	{
		const auto& entry = table.entries[ i ];

		wxString label = wxString::Format( "%d  %s", entry.iId, wxString::FromUTF8( entry.resource.c_str() ) );

		if( !entry.title.empty() )
			label += "  " + wxString::FromUTF8( entry.title.c_str() );
		else if( !entry.name.empty() && entry.name != entry.resource )
			label += "  " + wxString::FromUTF8( entry.name.c_str() );

		if( entry.iId > 0 )
			label += "  [tattoo]";

		if( !entry.files.empty() )
		{
			wxString files;

			for( const auto& file : entry.files )
				files += ( files.empty() ? "" : ", " ) + wxString( file );

			label += "  (" + files + ")";
		}

		const bool bSelected = wxString::FromUTF8( entry.resource.c_str() ).Lower() == selected;

		if( !filter.empty() && !bSelected && !label.Lower().Contains( filter ) )
			continue;

		m_pEntries->Append( label );
		m_ListEntries.push_back( static_cast<int>( i ) );

		if( bSelected )
			iSelection = static_cast<int>( m_ListEntries.size() ) - 1;
	}

	m_pEntries->SetSelection( iSelection );

	m_bUpdating = false;

	UpdateInfo();
}

void CCharacterHandsPanel::UpdateInfo()
{
	const auto& table = CStudioModelEntity::GetCharacterHandsTable();

	if( table.file.empty() )
	{
		m_pTableFile->SetLabelText( "Table: none (character_hands.json not found in the model's folders or next to the viewer)" );
		m_pMatches->SetValue( wxEmptyString );
		return;
	}

	m_pTableFile->SetLabelText( "Table: " + wxString::FromUTF8( table.file.c_str() ) );

	auto pEntity = GetEntity();

	if( !pEntity || !pEntity->GetModel() )
	{
		m_pMatches->SetValue( wxEmptyString );
		return;
	}

	if( CStudioModelEntity::GetCharacterHands().empty() )
	{
		m_pMatches->SetValue( "No character selected." );
		return;
	}

	const studiohdr_t* const pTexHdr = pEntity->GetModel()->GetTextureHeader();

	wxString text;

	for( const auto& match : pEntity->GetHandTextureMatches() )
	{
		const wxString textureName = pTexHdr && match.iTexture < pTexHdr->numtextures ? wxString( pTexHdr->GetTexture( match.iTexture )->name ) : wxString( "?" );
		const wxString type = match.iType >= 0 && static_cast<size_t>( match.iType ) < table.types.size() ? wxString( table.types[ match.iType ].type ) : wxString( "?" );

		text += wxString::Format( "%d %s (%s): ", match.iTexture, textureName, type );

		if( match.iUsedType < 0 )
		{
			text += "no gfx/tattoo file\n";
			continue;
		}

		text += wxString::FromUTF8( match.resolved.c_str() );

		if( match.iUsedType != match.iType )
			text += "  [other type: the matched one is missing]";

		if( match.bSizeChanged )
			text += wxString::Format( "  [coordinates %dx%d]", table.types[ match.iType ].iWidth, table.types[ match.iType ].iHeight );

		text += "\n";
	}

	if( text.empty() )
		text = "No texture of this model is a hand texture of the table.";

	m_pMatches->SetValue( text );
}

void CCharacterHandsPanel::OnFilterChanged( wxCommandEvent& )
{
	RefreshList();
}

void CCharacterHandsPanel::OnEntrySelected( wxCommandEvent& )
{
	if( m_bUpdating )
		return;

	const int iSelection = m_pEntries->GetSelection();

	if( iSelection == wxNOT_FOUND || static_cast<size_t>( iSelection ) >= m_ListEntries.size() )
		return;

	const auto& table = CStudioModelEntity::GetCharacterHandsTable();
	const int iEntry = m_ListEntries[ static_cast<size_t>( iSelection ) ];

	const std::string resource = iEntry >= 0 ? table.entries[ static_cast<size_t>( iEntry ) ].resource : std::string{};

	if( auto pEntity = GetEntity() )
		pEntity->SetCharacterHands( resource );

	UpdateInfo();
}

void CCharacterHandsPanel::OnReload( wxCommandEvent& )
{
	if( auto pEntity = GetEntity() )
		pEntity->ReloadCharacterHandsTable();

	RefreshList();
}
}
