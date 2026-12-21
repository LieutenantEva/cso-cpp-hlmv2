#include <algorithm>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <sstream>

#include <wx/listctrl.h>

#include "filesystem/CGameArchives.h"

#include "CArchiveBrowserDialog.h"

namespace ui
{
namespace
{
//Type filters: label and extensions (empty = all files).
struct TypeFilter
{
	const char* pszLabel;
	std::vector<const char*> extensions;
};

const TypeFilter TYPE_FILTERS[] =
{
	{ "Models (*.mdl, *.dol)", { ".mdl", ".dol" } },
	{ "Sprites (*.spr)", { ".spr" } },
	{ "Sounds (*.wav, *.ogg)", { ".wav", ".ogg" } },
	{ "Textures (*.bmp, *.tga, *.dds)", { ".bmp", ".tga", ".dds" } },
	{ "Text (*.json, *.txt, *.csv)", { ".json", ".txt", ".csv" } },
	{ "All files", {} },
};

bool EndsWith( const std::string& s, const char* pszSuffix )
{
	const size_t n = std::strlen( pszSuffix );
	return s.size() >= n && s.compare( s.size() - n, n, pszSuffix ) == 0;
}

std::string ToLowerAscii( std::string s )
{
	for( auto& c : s )
	{
		if( c >= 'A' && c <= 'Z' )
			c = static_cast<char>( c - 'A' + 'a' );
	}

	return s;
}

//Archive names are not always valid UTF-8: NAR stores the few non-ASCII names as cp949 bytes. wxString::FromUTF8 turns
//such a string into an empty one, so a name that is not valid UTF-8 is read as cp949 instead.
wxString ToWx( const std::string& s )
{
	if( s.empty() )
		return wxString();

	wxString out = wxString::FromUTF8( s.c_str(), s.size() );

	if( out.empty() )
	{
		const wxCSConv cp949( wxFONTENCODING_CP949 );
		out = wxString( s.c_str(), cp949, s.size() );

		if( out.empty() )
			out = wxString( s.c_str(), wxConvISO8859_1, s.size() );
	}

	return out;
}

wxString FormatSize( uint64_t size )
{
	if( size < 1024 )
		return wxString::Format( "%llu B", static_cast<unsigned long long>( size ) );

	if( size < 1024 * 1024 )
		return wxString::Format( "%.1f KiB", size / 1024.0 );

	return wxString::Format( "%.1f MiB", size / ( 1024.0 * 1024.0 ) );
}
}

class CArchiveListCtrl final : public wxListCtrl
{
public:
	CArchiveListCtrl( CArchiveBrowserDialog* pDialog )
		: wxListCtrl( pDialog, wxID_ANY, wxDefaultPosition, wxSize( 900, 450 ), wxLC_REPORT | wxLC_VIRTUAL | wxLC_SINGLE_SEL )
		, m_pDialog( pDialog )
	{
		AppendColumn( "Path", wxLIST_FORMAT_LEFT, 600 );
		AppendColumn( "Size", wxLIST_FORMAT_RIGHT, 90 );
		AppendColumn( "Archive", wxLIST_FORMAT_LEFT, 170 );
	}

	wxString OnGetItemText( long lItem, long lColumn ) const override
	{
		const auto& item = m_pDialog->GetFilteredItem( lItem );

		switch( lColumn )
		{
		case 0: return ToWx( item.path );
		case 1: return FormatSize( item.size );
		default: return ToWx( item.archive );
		}
	}

private:
	CArchiveBrowserDialog* const m_pDialog;
};

CArchiveBrowserDialog::CArchiveBrowserDialog( wxWindow* pParent )
	: wxDialog( pParent, wxID_ANY, "Game Archives", wxDefaultPosition, wxDefaultSize, wxDEFAULT_DIALOG_STYLE | wxRESIZE_BORDER )
{
	const auto& archives = filesystem::CGameArchives::Instance().GetArchives();

	archives.ForEachEntry( [ & ]( const csoarc::FoundFile& file )
		{
			Item item;
			item.path = file.archivePath;
			item.lower = ToLowerAscii( file.archivePath );
			item.size = file.size;

			const std::string& szArchive = file.source == csoarc::FoundFile::Source::Package
				? archives.Packages()[ file.archive ]->Path()
				: archives.Nars()[ file.archive ]->Path();

			item.archive = std::filesystem::u8path( szArchive ).filename().u8string();

			m_Items.emplace_back( std::move( item ) );
		} );

	std::sort( m_Items.begin(), m_Items.end(), []( const Item& lhs, const Item& rhs ) { return lhs.lower < rhs.lower; } );

	m_pType = new wxChoice( this, wxID_ANY );

	for( const auto& filter : TYPE_FILTERS )
		m_pType->Append( filter.pszLabel );

	m_pType->SetSelection( 0 );

	m_pFilter = new wxTextCtrl( this, wxID_ANY );
	m_pFilter->SetHint( "Filter: words of the path, e.g. \"v_ak47\" or \"player buff\"" );

	m_pList = new CArchiveListCtrl( this );

	m_pCount = new wxStaticText( this, wxID_ANY, wxEmptyString );

	auto pOpen = new wxButton( this, wxID_OPEN, "Open" );
	auto pExtract = new wxButton( this, wxID_ANY, "Extract..." );
	auto pClose = new wxButton( this, wxID_CANCEL, "Close" );

	m_pType->Bind( wxEVT_CHOICE, &CArchiveBrowserDialog::OnFilterChanged, this );
	m_pFilter->Bind( wxEVT_TEXT, &CArchiveBrowserDialog::OnFilterChanged, this );
	m_pList->Bind( wxEVT_LIST_ITEM_ACTIVATED, &CArchiveBrowserDialog::OnItemActivated, this );
	pOpen->Bind( wxEVT_BUTTON, &CArchiveBrowserDialog::OnOpen, this );
	pExtract->Bind( wxEVT_BUTTON, &CArchiveBrowserDialog::OnExtract, this );

	//Layout
	auto pFilterSizer = new wxBoxSizer( wxHORIZONTAL );
	pFilterSizer->Add( m_pType, wxSizerFlags().Border( wxRIGHT, 5 ) );
	pFilterSizer->Add( m_pFilter, wxSizerFlags( 1 ).Expand() );

	auto pButtons = new wxBoxSizer( wxHORIZONTAL );
	pButtons->Add( m_pCount, wxSizerFlags( 1 ).CenterVertical() );
	pButtons->Add( pOpen, wxSizerFlags().Border( wxLEFT, 5 ) );
	pButtons->Add( pExtract, wxSizerFlags().Border( wxLEFT, 5 ) );
	pButtons->Add( pClose, wxSizerFlags().Border( wxLEFT, 5 ) );

	auto pSizer = new wxBoxSizer( wxVERTICAL );
	pSizer->Add( pFilterSizer, wxSizerFlags().Expand().Border( wxALL, 5 ) );
	pSizer->Add( m_pList, wxSizerFlags( 1 ).Expand().Border( wxLEFT | wxRIGHT, 5 ) );
	pSizer->Add( pButtons, wxSizerFlags().Expand().Border( wxALL, 5 ) );

	SetSizerAndFit( pSizer );

	SetEscapeId( wxID_CANCEL );

	ApplyFilter();

	m_pFilter->SetFocus();
}

CArchiveBrowserDialog::~CArchiveBrowserDialog()
{
}

void CArchiveBrowserDialog::ApplyFilter()
{
	const int iType = m_pType->GetSelection();
	const auto& extensions = TYPE_FILTERS[ iType >= 0 ? iType : 0 ].extensions;

	std::vector<std::string> words;
	{
		std::istringstream stream( ToLowerAscii( m_pFilter->GetValue().utf8_str().data() ) );

		for( std::string word; stream >> word; )
		{
			std::replace( word.begin(), word.end(), '\\', '/' );
			words.emplace_back( std::move( word ) );
		}
	}

	m_Filtered.clear();

	for( size_t i = 0; i < m_Items.size(); ++i )
	{
		const auto& item = m_Items[ i ];

		if( !extensions.empty() &&
			std::none_of( extensions.begin(), extensions.end(), [ & ]( const char* pszExt ) { return EndsWith( item.lower, pszExt ); } ) )
			continue;

		if( std::any_of( words.begin(), words.end(), [ & ]( const std::string& word ) { return item.lower.find( word ) == std::string::npos; } ) )
			continue;

		m_Filtered.push_back( i );
	}

	m_pList->SetItemCount( static_cast<long>( m_Filtered.size() ) );
	m_pList->Refresh();

	m_pCount->SetLabel( wxString::Format( "%zu of %zu files", m_Filtered.size(), m_Items.size() ) );
}

long CArchiveBrowserDialog::GetSelection() const
{
	return m_pList->GetNextItem( -1, wxLIST_NEXT_ALL, wxLIST_STATE_SELECTED );
}

void CArchiveBrowserDialog::OnFilterChanged( wxCommandEvent& )
{
	ApplyFilter();
}

void CArchiveBrowserDialog::OnItemActivated( wxListEvent& event )
{
	m_pList->SetItemState( event.GetIndex(), wxLIST_STATE_SELECTED, wxLIST_STATE_SELECTED );

	wxCommandEvent dummy;
	OnOpen( dummy );
}

void CArchiveBrowserDialog::OnOpen( wxCommandEvent& )
{
	const long lSelection = GetSelection();

	if( lSelection < 0 || static_cast<size_t>( lSelection ) >= m_Filtered.size() )
		return;

	m_szSelected = GetFilteredItem( lSelection ).path;

	EndModal( wxID_OK );
}

void CArchiveBrowserDialog::OnExtract( wxCommandEvent& )
{
	const long lSelection = GetSelection();

	if( lSelection < 0 || static_cast<size_t>( lSelection ) >= m_Filtered.size() )
		return;

	const auto& item = GetFilteredItem( lSelection );

	const auto fileName = item.path.substr( item.path.find_last_of( '/' ) + 1 );

	wxFileDialog dlg( this, "Extract file", wxEmptyString, ToWx( fileName ), "All Files (*.*)|*.*",
		wxFD_SAVE | wxFD_OVERWRITE_PROMPT );

	if( dlg.ShowModal() == wxID_CANCEL )
		return;

	const auto& archives = filesystem::CGameArchives::Instance().GetArchives();

	csoarc::FoundFile file;
	std::vector<uint8_t> data;

	if( !archives.FindArchivePath( item.path, file ) || !archives.Read( file, data ) )
	{
		wxMessageBox( wxString::Format( "Could not read \"%s\" from the archives.", ToWx( item.path ) ) );
		return;
	}

	std::ofstream stream( std::filesystem::u8path( dlg.GetPath().utf8_str().data() ), std::ios::binary | std::ios::trunc );
	stream.write( reinterpret_cast<const char*>( data.data() ), static_cast<std::streamsize>( data.size() ) );

	if( !stream )
		wxMessageBox( wxString::Format( "Could not write \"%s\".", dlg.GetPath() ) );
}
}
