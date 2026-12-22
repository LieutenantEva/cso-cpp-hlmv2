#include <wx/sizer.h>
#include <wx/gbsizer.h>
#include <wx/listbox.h>
#include <wx/stattext.h>
#include <wx/textctrl.h>
#include <wx/button.h>
#include <wx/checkbox.h>

#include "shared/studiomodel/CStudioModel.h"
#include "game/entity/CStudioModelEntity.h"

#include "../CModelViewerApp.h"
#include "../../CHLMVState.h"

#include "CWeaponPaintPanel.h"

namespace hlmv
{
CWeaponPaintPanel::CWeaponPaintPanel( wxWindow* pParent, CModelViewerApp* const pHLMV )
	: CBaseControlPanel( pParent, "Weapon Paint", pHLMV )
{
	wxWindow* const pElemParent = GetElementParent();

	m_pPaints = new wxListBox( pElemParent, wxID_ANY, wxDefaultPosition, wxSize( 320, 130 ) );
	m_pPaints->Bind( wxEVT_LISTBOX, &CWeaponPaintPanel::OnPaintSelected, this );

	m_pFilter = new wxStaticText( pElemParent, wxID_ANY, wxEmptyString, wxDefaultPosition, wxSize( 320, -1 ) );

	m_pConfigFile = new wxStaticText( pElemParent, wxID_ANY, "Config: none", wxDefaultPosition, wxSize( 480, wxDefaultSize.GetY() ),
		wxST_ELLIPSIZE_MIDDLE );

	m_pTextures = new wxTextCtrl( pElemParent, wxID_ANY, wxEmptyString, wxDefaultPosition, wxSize( 480, 110 ),
		wxTE_MULTILINE | wxTE_READONLY | wxTE_DONTWRAP );

	m_pReload = new wxButton( pElemParent, wxID_ANY, "Reload" );
	m_pReload->Bind( wxEVT_BUTTON, &CWeaponPaintPanel::OnReload, this );

	m_pIgnoreItemIds = new wxCheckBox( pElemParent, wxID_ANY, "Ignore item id mapping" );
	m_pIgnoreItemIds->SetToolTip( "List every paint the model has textures for, also those the weapon's paint list "
		"(data\\csomv\\metadata\\WeaponPaints.json, else WeaponPaint_ItemID.csv) leaves out" );
	m_pIgnoreItemIds->SetValue( CStudioModelEntity::IsIgnoringWeaponPaintItems() );
	m_pIgnoreItemIds->Bind( wxEVT_CHECKBOX, &CWeaponPaintPanel::OnIgnoreItemIds, this );

	auto sizer = new wxBoxSizer( wxHORIZONTAL );

	{
		auto listSizer = new wxBoxSizer( wxVERTICAL );
		listSizer->Add( new wxStaticText( pElemParent, wxID_ANY, "Paint (item id, name):" ) );
		listSizer->Add( m_pPaints, wxSizerFlags().Expand() );
		listSizer->Add( m_pFilter, wxSizerFlags().Expand() );
		sizer->Add( listSizer );
	}

	sizer->AddSpacer( 10 );

	{
		auto infoSizer = new wxGridBagSizer( 2, 4 );

		infoSizer->Add( m_pReload, wxGBPosition( 0, 0 ), wxDefaultSpan );
		infoSizer->Add( m_pIgnoreItemIds, wxGBPosition( 0, 1 ), wxDefaultSpan, wxALIGN_CENTER_VERTICAL );
		infoSizer->Add( m_pConfigFile, wxGBPosition( 1, 0 ), wxGBSpan( 1, 2 ), wxEXPAND );
		infoSizer->Add( new wxStaticText( pElemParent, wxID_ANY, "Textures of the selected paint:" ), wxGBPosition( 2, 0 ), wxGBSpan( 1, 2 ) );
		infoSizer->Add( m_pTextures, wxGBPosition( 3, 0 ), wxGBSpan( 1, 2 ), wxEXPAND );

		sizer->Add( infoSizer );
	}

	GetMainSizer()->Add( sizer );
}

CWeaponPaintPanel::~CWeaponPaintPanel()
{
}

CStudioModelEntity* CWeaponPaintPanel::GetEntity() const
{
	return m_pHLMV->GetState()->GetEntity();
}

void CWeaponPaintPanel::InitializeUI()
{
	RefreshList();
}

void CWeaponPaintPanel::PanelActivated()
{
	RefreshList();
}

void CWeaponPaintPanel::RefreshList()
{
	m_bUpdating = true;

	m_pPaints->Clear();

	auto pEntity = GetEntity();

	m_pPaints->Append( "None (model textures)" );

	int iSelection = 0;

	if( pEntity )
	{
		const auto& paints = pEntity->GetWeaponPaints();

		for( size_t i = 0; i < paints.size(); ++i )
		{
			const auto& paint = paints[ i ];

			wxString label = wxString::Format( "%d  %s", paint.iId, wxString::FromUTF8( paint.name.c_str() ) );

			if( !paint.title.empty() )
				label += "  (" + wxString::FromUTF8( paint.title.c_str() ) + ")";

			m_pPaints->Append( label );

			if( paint.iId == pEntity->GetWeaponPaint() )
				iSelection = static_cast<int>( i ) + 1;
		}
	}

	m_pPaints->SetSelection( iSelection );

	const wxString filter = pEntity ? wxString::FromUTF8( pEntity->GetWeaponPaintFilter().c_str() ) : wxString();
	m_pFilter->SetLabelText( filter );
	m_pFilter->Wrap( 320 );
	GetMainSizer()->Layout();

	m_bUpdating = false;

	UpdateInfo();
}

void CWeaponPaintPanel::UpdateInfo()
{
	auto pEntity = GetEntity();

	if( !pEntity || pEntity->GetWeaponPaintFile().empty() )
	{
		m_pConfigFile->SetLabelText( "Config: none (no <model>.weaponpaint.json next to the model or in data\\csomv\\weaponpaints\\; not in the game's paint table)" );
		m_pTextures->SetValue( wxEmptyString );
		return;
	}

	m_pConfigFile->SetLabelText( "Config: " + wxString::FromUTF8( pEntity->GetWeaponPaintFile().c_str() ) );

	const int iPaint = pEntity->GetWeaponPaint();

	//The applied paint's textures of one model: "index name <- image (resolved file)".
	auto listTextures = [ = ]( const studiomdl::CStudioModel* pModel, const std::vector<CStudioModelEntity::WeaponPaint>& paints )
	{
		wxString text;

		const studiohdr_t* const pTexHdr = pModel ? pModel->GetTextureHeader() : nullptr;

		for( const auto& paint : paints )
		{
			if( paint.iId != iPaint )
				continue;

			for( const auto& texture : paint.textures )
			{
				wxString modelTexture = "?";

				if( pTexHdr && texture.iIndex >= 0 && texture.iIndex < pTexHdr->numtextures )
					modelTexture = pTexHdr->GetTexture( texture.iIndex )->name;

				const auto slash = texture.file.find_last_of( "/\\" );
				const std::string baseName = slash != std::string::npos ? texture.file.substr( slash + 1 ) : texture.file;

				text += wxString::Format( "%d %s <- %s", texture.iIndex, modelTexture, wxString::FromUTF8( baseName.c_str() ) );
				text += texture.resolved.empty() ? "  [not found]\n" : "  (" + wxString::FromUTF8( texture.resolved.c_str() ) + ")\n";
			}
		}

		return text;
	};

	wxString text = listTextures( pEntity->GetModel(), pEntity->GetWeaponPaints() );

	//View model parts are painted from their own rows (or <part>.weaponpaint.json) with the same paint id.
	for( const auto& part : pEntity->GetViewModelParts() )
	{
		if( iPaint == 0 )
			break;

		text += "\nPart " + wxString::FromUTF8( part.modelName.c_str() ) + ": ";

		if( part.paintFile.empty() )
		{
			text += "no weapon paints\n";
			continue;
		}

		const wxString partText = listTextures( part.pModel.get(), part.paints );

		text += wxString::FromUTF8( part.paintFile.c_str() ) + "\n";
		text += partText.empty() ? wxString( "not in this paint\n" ) : partText;
	}

	m_pTextures->SetValue( text );
}

void CWeaponPaintPanel::OnPaintSelected( wxCommandEvent& )
{
	if( m_bUpdating )
		return;

	auto pEntity = GetEntity();

	if( !pEntity )
		return;

	const int iSelection = m_pPaints->GetSelection();
	const auto& paints = pEntity->GetWeaponPaints();

	int iId = 0;

	if( iSelection > 0 && static_cast<size_t>( iSelection ) <= paints.size() )
		iId = paints[ static_cast<size_t>( iSelection - 1 ) ].iId;

	pEntity->SetWeaponPaint( iId );

	UpdateInfo();
}

void CWeaponPaintPanel::OnReload( wxCommandEvent& )
{
	if( auto pEntity = GetEntity() )
		pEntity->ReloadWeaponPaintConfig();

	RefreshList();
}

void CWeaponPaintPanel::OnIgnoreItemIds( wxCommandEvent& )
{
	CStudioModelEntity::SetIgnoreWeaponPaintItems( m_pIgnoreItemIds->GetValue() );

	if( auto pEntity = GetEntity() )
		pEntity->RefillWeaponPaintList();

	RefreshList();
}
}
