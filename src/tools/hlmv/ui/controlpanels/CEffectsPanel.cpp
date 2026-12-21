#include <vector>

#include <wx/listctrl.h>
#include <wx/textctrl.h>

#include "game/entity/CStudioModelEntity.h"

#include "../CModelViewerApp.h"
#include "../../CHLMVState.h"

#include "CEffectsPanel.h"

namespace hlmv
{
namespace
{
struct Column
{
	const char* pszTitle;
	int iWidth;
	std::string modeldata::Row::* pText;
};

const Column COLUMNS[] =
{
	{ "Source", 55, &modeldata::Row::source },
	{ "Model", 150, &modeldata::Row::model },
	{ "Trigger", 200, &modeldata::Row::trigger },
	{ "When", 150, &modeldata::Row::when },
	{ "Type", 75, &modeldata::Row::action },
	{ "Settings", 420, &modeldata::Row::details }
};
}

CEffectsPanel::CEffectsPanel( wxWindow* pParent, CModelViewerApp* const pHLMV )
	: CBaseControlPanel( pParent, "Events & Effects", pHLMV )
{
	//A tab reads "&" as the mark of an access key.
	SetTabLabel( "Events && Effects" );

	wxWindow* const pElemParent = GetElementParent();

	//Small minimum sizes: the list scrolls, and the tab's height is that of the tallest page.
	m_pList = new wxListCtrl( pElemParent, wxID_ANY, wxDefaultPosition, FromDIP( wxSize( 500, 80 ) ), wxLC_REPORT | wxLC_SINGLE_SEL );

	for( const auto& column : COLUMNS )
		m_pList->AppendColumn( column.pszTitle, wxLIST_FORMAT_LEFT, FromDIP( column.iWidth ) );

	m_pList->Bind( wxEVT_LIST_ITEM_SELECTED, &CEffectsPanel::OnRowSelected, this );

	m_pNote = new wxTextCtrl( pElemParent, wxID_ANY, wxEmptyString, wxDefaultPosition, FromDIP( wxSize( 260, 80 ) ), wxTE_MULTILINE | wxTE_READONLY );

	auto pSizer = new wxBoxSizer( wxHORIZONTAL );
	pSizer->Add( m_pList, wxSizerFlags( 3 ).Expand().Border() );
	pSizer->Add( m_pNote, wxSizerFlags( 1 ).Expand().Border( wxTOP | wxRIGHT | wxBOTTOM ) );

	GetMainSizer()->Add( pSizer, wxSizerFlags( 1 ).Expand() );
}

void CEffectsPanel::InitializeUI()
{
	m_pList->Freeze();
	m_pList->DeleteAllItems();

	if( const auto pEntity = m_pHLMV->GetState()->GetEntity(); pEntity )
	{
		for( const auto& row : pEntity->GetDataRows() )
		{
			const long iItem = m_pList->InsertItem( m_pList->GetItemCount(), wxString::FromUTF8( row.source ) );

			for( int i = 1; i < static_cast<int>( WXSIZEOF( COLUMNS ) ); ++i )
				m_pList->SetItem( iItem, i, wxString::FromUTF8( row.*COLUMNS[ i ].pText ) );
		}
	}

	m_pList->Thaw();

	m_pNote->ChangeValue( m_pList->GetItemCount() > 0 ? "Select a row to see its note." : "The model's data has no events or effects." );
}

void CEffectsPanel::PanelActivated()
{
	//A variant can have a list of its own.
	InitializeUI();
}

void CEffectsPanel::OnRowSelected( wxListEvent& event )
{
	const auto pEntity = m_pHLMV->GetState()->GetEntity();

	if( !pEntity || event.GetIndex() < 0 || static_cast<size_t>( event.GetIndex() ) >= pEntity->GetDataRows().size() )
		return;

	const auto& row = pEntity->GetDataRows()[ static_cast<size_t>( event.GetIndex() ) ];

	std::string text;

	for( const auto& column : COLUMNS )
	{
		if( const auto& value = row.*column.pText; !value.empty() )
			text += std::string( column.pszTitle ) + ": " + value + "\n";
	}

	if( !row.note.empty() )
		text += "\n" + row.note;

	m_pNote->ChangeValue( wxString::FromUTF8( text ) );
}
}
