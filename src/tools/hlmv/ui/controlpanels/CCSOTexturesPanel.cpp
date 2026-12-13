#include <algorithm>

#include <wx/sizer.h>
#include <wx/gbsizer.h>
#include <wx/choice.h>
#include <wx/slider.h>
#include <wx/spinctrl.h>
#include <wx/stattext.h>
#include <wx/textctrl.h>

#include "shared/Utility.h"
#include "shared/studiomodel/CStudioModel.h"
#include "shared/studiomodel/StudioEnvMap.h"
#include "game/entity/CStudioModelEntity.h"

#include "../CModelViewerApp.h"
#include "../../CHLMVState.h"

#include "CTexturesPanel.h"
#include "CCSOTexturesPanel.h"

namespace hlmv
{
namespace
{
const int CHOICE_WIDTH = 170;

//Env map preview choice: "Texture's own", "None", then the token ids.
const int ENVMAP_CHOICE_OWN = 0;
const int ENVMAP_CHOICE_NONE = 1;
const int ENVMAP_CHOICE_FIRST_ID = 2;
const int ENVMAP_MAX_ID = 99;

const char* NameBlendToString( studiomdl::TextureNameBlend blend )
{
	switch( blend )
	{
	case studiomdl::TextureNameBlend::Alpha:			return "alpha";
	case studiomdl::TextureNameBlend::Additive:			return "additive";
	case studiomdl::TextureNameBlend::AdditiveAlpha:	return "additive alpha";
	default:											return "none";
	}
}

const char* MaterialCullToString( studiomdl::MaterialCullMode cull )
{
	switch( cull )
	{
	case studiomdl::MaterialCullMode::Front:	return "front";
	case studiomdl::MaterialCullMode::Back:		return "back";
	case studiomdl::MaterialCullMode::Off:		return "off";
	default:									return nullptr;
	}
}

const char* MaterialBlendToString( studiomdl::MaterialBlendMode blend )
{
	switch( blend )
	{
	case studiomdl::MaterialBlendMode::Opaque:		return "opaque";
	case studiomdl::MaterialBlendMode::Masked:		return "masked";
	case studiomdl::MaterialBlendMode::Translucent:	return "translucent";
	case studiomdl::MaterialBlendMode::Additive:	return "additive";
	case studiomdl::MaterialBlendMode::Modulate:	return "modulate";
	default:										return nullptr;
	}
}
}

CCSOTexturesPanel::CCSOTexturesPanel( wxWindow* pParent, CModelViewerApp* const pHLMV )
	: CBaseControlPanel( pParent, "CSO Textures", pHLMV )
{
	SetTabLabel( "Textures" );

	wxWindow* const pElemParent = GetElementParent();

	m_pTextureSize = new wxStaticText( pElemParent, wxID_ANY, "Texture (size: Undefined x Undefined)" );

	m_pTexture = new wxChoice( pElemParent, wxID_ANY, wxDefaultPosition, wxSize( 200, wxDefaultSize.GetHeight() ) );
	m_pTexture->Bind( wxEVT_CHOICE, &CCSOTexturesPanel::OnTextureChanged, this );

	m_pScaleTextureViewSize = new wxStaticText( pElemParent, wxID_ANY, "Scale Texture View (Undefinedx)" );

	m_pScaleTextureView = new wxSlider( pElemParent, wxID_ANY, CTexturesPanel::TEXTUREVIEW_SLIDER_DEFAULT,
		CTexturesPanel::TEXTUREVIEW_SLIDER_MIN, CTexturesPanel::TEXTUREVIEW_SLIDER_MAX );
	m_pScaleTextureView->Bind( wxEVT_SLIDER, &CCSOTexturesPanel::OnScaleChanged, this );

	m_pTextureInfo = new wxTextCtrl( pElemParent, wxID_ANY, wxEmptyString, wxDefaultPosition, wxSize( 330, 110 ),
		wxTE_MULTILINE | wxTE_READONLY | wxTE_DONTWRAP );

	m_pEnvMapPreview = new wxChoice( pElemParent, wxID_ANY, wxDefaultPosition, wxSize( 120, wxDefaultSize.GetHeight() ) );
	m_pEnvMapPreview->Append( "Texture's own" );
	m_pEnvMapPreview->Append( "None" );

	for( int i = 0; i <= ENVMAP_MAX_ID; ++i )
		m_pEnvMapPreview->Append( wxString::Format( "@%03d", i ) );

	m_pEnvMapPreview->SetToolTip(
		"Draws the texture with another environment map (shader/@NNN.txt), for a preview only.\n"
		"The \"@NNN\" token in the texture name selects it in game; names can't be edited." );
	m_pEnvMapPreview->Bind( wxEVT_CHOICE, &CCSOTexturesPanel::OnEnvMapPreviewChanged, this );

	m_pUVScrollU = new wxSpinCtrlDouble( pElemParent, wxID_ANY, wxEmptyString, wxDefaultPosition, wxSize( 80, wxDefaultSize.GetY() ),
		wxSP_ARROW_KEYS, -20.0, 20.0, 0.0, 0.1 );
	m_pUVScrollU->SetDigits( 2 );
	m_pUVScrollU->Bind( wxEVT_SPINCTRLDOUBLE, &CCSOTexturesPanel::OnUVScrollChanged, this );

	m_pUVScrollV = new wxSpinCtrlDouble( pElemParent, wxID_ANY, wxEmptyString, wxDefaultPosition, wxSize( 80, wxDefaultSize.GetY() ),
		wxSP_ARROW_KEYS, -20.0, 20.0, 0.0, 0.1 );
	m_pUVScrollV->SetDigits( 2 );
	m_pUVScrollV->Bind( wxEVT_SPINCTRLDOUBLE, &CCSOTexturesPanel::OnUVScrollChanged, this );

	m_pScrollBodyPart = new wxChoice( pElemParent, wxID_ANY, wxDefaultPosition, wxSize( CHOICE_WIDTH, wxDefaultSize.GetY() ) );
	m_pScrollBodyPart->Bind( wxEVT_CHOICE, &CCSOTexturesPanel::OnScrollBodyPartChanged, this );

	m_pScrollU = new wxSpinCtrl( pElemParent, wxID_ANY, wxEmptyString, wxDefaultPosition, wxSize( 80, wxDefaultSize.GetY() ),
		wxSP_ARROW_KEYS, -2550, 2550, 0 );
	m_pScrollU->Bind( wxEVT_SPINCTRL, &CCSOTexturesPanel::OnScrollSpeedChanged, this );

	m_pScrollV = new wxSpinCtrl( pElemParent, wxID_ANY, wxEmptyString, wxDefaultPosition, wxSize( 80, wxDefaultSize.GetY() ),
		wxSP_ARROW_KEYS, -2550, 2550, 0 );
	m_pScrollV->Bind( wxEVT_SPINCTRL, &CCSOTexturesPanel::OnScrollSpeedChanged, this );

	m_pScrollInfo = new wxStaticText( pElemParent, wxID_ANY, wxEmptyString, wxDefaultPosition, wxSize( CHOICE_WIDTH + 60, 48 ) );

	//Layout
	auto sizer = new wxBoxSizer( wxHORIZONTAL );

	{
		auto textureSettingSizer = new wxBoxSizer( wxVERTICAL );

		textureSettingSizer->Add( m_pTextureSize, wxSizerFlags().Expand() );
		textureSettingSizer->Add( m_pTexture, wxSizerFlags().Expand() );
		textureSettingSizer->Add( m_pScaleTextureViewSize, wxSizerFlags().Expand() );
		textureSettingSizer->Add( m_pScaleTextureView, wxSizerFlags().Expand() );

		sizer->Add( textureSettingSizer );
	}

	sizer->AddSpacer( 10 );

	sizer->Add( m_pTextureInfo );

	sizer->AddSpacer( 10 );

	{
		auto textureSizer = new wxGridBagSizer( 2, 4 );

		int iRow = 0;

		textureSizer->Add( new wxStaticText( pElemParent, wxID_ANY, "Env map preview:" ), wxGBPosition( iRow, 0 ), wxDefaultSpan, wxALIGN_CENTER_VERTICAL );
		textureSizer->Add( m_pEnvMapPreview, wxGBPosition( iRow++, 1 ), wxDefaultSpan, wxEXPAND );

		textureSizer->Add( new wxStaticText( pElemParent, wxID_ANY, "UV Scroll U:" ), wxGBPosition( iRow, 0 ), wxDefaultSpan, wxALIGN_CENTER_VERTICAL );
		textureSizer->Add( m_pUVScrollU, wxGBPosition( iRow++, 1 ), wxDefaultSpan, wxEXPAND );

		textureSizer->Add( new wxStaticText( pElemParent, wxID_ANY, "UV Scroll V:" ), wxGBPosition( iRow, 0 ), wxDefaultSpan, wxALIGN_CENTER_VERTICAL );
		textureSizer->Add( m_pUVScrollV, wxGBPosition( iRow++, 1 ), wxDefaultSpan, wxEXPAND );

		sizer->Add( textureSizer );
	}

	sizer->AddSpacer( 10 );

	{
		//The client's per-bodypart scroll speeds (ISharedDataMgr bodypart table, set in weapon deploy code).
		auto scrollSizer = new wxGridBagSizer( 2, 4 );

		int iRow = 0;

		scrollSizer->Add( new wxStaticText( pElemParent, wxID_ANY, "Bodypart UV scroll (1/255 texture per second):" ),
			wxGBPosition( iRow++, 0 ), wxGBSpan( 1, 2 ), wxALIGN_CENTER_VERTICAL );

		scrollSizer->Add( new wxStaticText( pElemParent, wxID_ANY, "Bodypart:" ), wxGBPosition( iRow, 0 ), wxDefaultSpan, wxALIGN_CENTER_VERTICAL );
		scrollSizer->Add( m_pScrollBodyPart, wxGBPosition( iRow++, 1 ), wxDefaultSpan, wxEXPAND );

		scrollSizer->Add( new wxStaticText( pElemParent, wxID_ANY, "U speed:" ), wxGBPosition( iRow, 0 ), wxDefaultSpan, wxALIGN_CENTER_VERTICAL );
		scrollSizer->Add( m_pScrollU, wxGBPosition( iRow++, 1 ), wxDefaultSpan, wxALIGN_CENTER_VERTICAL );

		scrollSizer->Add( new wxStaticText( pElemParent, wxID_ANY, "V speed:" ), wxGBPosition( iRow, 0 ), wxDefaultSpan, wxALIGN_CENTER_VERTICAL );
		scrollSizer->Add( m_pScrollV, wxGBPosition( iRow++, 1 ), wxDefaultSpan, wxALIGN_CENTER_VERTICAL );

		scrollSizer->Add( m_pScrollInfo, wxGBPosition( iRow++, 0 ), wxGBSpan( 1, 2 ), wxEXPAND );

		sizer->Add( scrollSizer );
	}

	GetMainSizer()->Add( sizer );
}

CCSOTexturesPanel::~CCSOTexturesPanel()
{
}

CStudioModelEntity* CCSOTexturesPanel::GetEntity() const
{
	return m_pHLMV->GetState()->GetEntity();
}

void CCSOTexturesPanel::MarkChanged()
{
	m_pHLMV->GetState()->modelChanged = true;
}

void CCSOTexturesPanel::PanelActivated()
{
	auto pState = m_pHLMV->GetState();

	pState->showTexture = true;
	pState->showTextureReplacement = true;

	//The GoldSrc Textures panel shares the texture view: show this panel's texture and scale.
	if( m_pTexture->GetSelection() != wxNOT_FOUND )
		SetTexture( m_pTexture->GetSelection() );

	SetScale( static_cast<int>( pState->textureScale ) );
}

void CCSOTexturesPanel::PanelDeactivated()
{
	m_pHLMV->GetState()->showTexture = false;
	m_pHLMV->GetState()->showTextureReplacement = false;
}

void CCSOTexturesPanel::InitializeUI()
{
	m_bUpdating = true;

	m_pTexture->Clear();

	bool bSuccess = false;

	if( auto pEntity = GetEntity(); pEntity && pEntity->GetModel() )
	{
		if( const studiohdr_t* const pHdr = pEntity->GetModel()->GetTextureHeader(); pHdr && pHdr->numtextures > 0 )
		{
			const mstudiotexture_t* const pTextures = pHdr->GetTextures();

			wxArrayString names;

			for( int i = 0; i < pHdr->numtextures; ++i )
				names.Add( pTextures[ i ].name );

			m_pTexture->Append( names );

			bSuccess = true;
		}
	}

	m_bUpdating = false;

	this->Enable( bSuccess );

	if( bSuccess )
	{
		m_pTexture->SetSelection( 0 );
		UpdateTextureInfo();
	}
	else
		m_pTextureInfo->SetValue( wxEmptyString );

	SetScale( CTexturesPanel::TEXTUREVIEW_SLIDER_DEFAULT );

	RefreshScrollBodyParts();
}

void CCSOTexturesPanel::SetTexture( int iIndex )
{
	auto pState = m_pHLMV->GetState();

	pState->iOldTextureXOffset = pState->iOldTextureYOffset = pState->iTextureXOffset = pState->iTextureYOffset = 0;

	if( iIndex < 0 || static_cast<unsigned int>( iIndex ) >= m_pTexture->GetCount() )
		return;

	m_pTexture->SetSelection( iIndex );

	pState->texture = iIndex;
	pState->pUVMesh = nullptr;

	UpdateTextureInfo();
}

void CCSOTexturesPanel::SetScale( int iScale, const bool bSetSlider )
{
	iScale = clamp( iScale, static_cast<int>( CTexturesPanel::TEXTUREVIEW_SLIDER_MIN ), static_cast<int>( CTexturesPanel::TEXTUREVIEW_SLIDER_MAX ) );

	m_pHLMV->GetState()->textureScale = iScale;

	if( bSetSlider )
		m_pScaleTextureView->SetValue( iScale );

	m_pScaleTextureViewSize->SetLabelText( wxString::Format( "Scale Texture View (%dx)", iScale ) );
}

void CCSOTexturesPanel::UpdateTextureInfo()
{
	auto pEntity = GetEntity();
	const int iTexture = m_pTexture->GetSelection();

	if( !pEntity || !pEntity->GetModel() || iTexture == wxNOT_FOUND )
	{
		m_pTextureSize->SetLabelText( "Texture" );
		m_pTextureInfo->SetValue( wxEmptyString );
		return;
	}

	auto pModel = pEntity->GetModel();
	const studiohdr_t* const pHdr = pModel->GetTextureHeader();
	const mstudiotexture_t& texture = pHdr->GetTextures()[ iTexture ];
	const auto& config = pModel->GetConfig();

	m_pTextureSize->SetLabelText( wxString::Format( "Texture (size: %d x %d)", texture.width, texture.height ) );

	wxString info;

	//"#WWWHHH" names: coordinates are measured in the size from the name.
	int iUVWidth, iUVHeight;
	pModel->GetTextureUVSize( iTexture, iUVWidth, iUVHeight );

	if( iUVWidth != texture.width || iUVHeight != texture.height )
		info += wxString::Format( "UV size: %d x %d (from the name)\n", iUVWidth, iUVHeight );

	if( const auto nameState = studiomdl::CStudioModelConfig::DecodeTextureName( texture.name ); nameState.bPrefixed )
	{
		info += wxString::Format( "\"$\" state: cull %s, depth write %s, blend %s\n",
			nameState.bCull ? "on" : "off", nameState.bDepthWrite ? "on" : "off", NameBlendToString( nameState.blend ) );
	}

	if( const int tokenId = studiomdl::GetEnvMapTokenId( texture.name ); tokenId >= 0 )
	{
		studiomdl::EnvMapMaterial material;
		const bool bKnown = studiomdl::LoadEnvMapMaterial( pModel->GetFileName(), tokenId, material );
		const bool bLoaded = config.GetEnvMap( iTexture ).cubeTexture != 0;

		info += wxString::Format( "Env map: @%03d, cube \"%s\"%s\n", tokenId, bKnown ? material.cubeName.c_str() : "?",
			bLoaded ? "" : " (files not found)" );
	}

	{
		const auto material = config.GetMaterialOverride( iTexture );
		const char* const pszCull = MaterialCullToString( material.cull );
		const char* const pszBlend = MaterialBlendToString( material.blend );

		if( pszCull || pszBlend )
		{
			info += wxString::Format( "common.json: cull %s, blend %s\n", pszCull ? pszCull : "unset", pszBlend ? pszBlend : "unset" );
		}
	}

	//The replacement: hands win over the weapon paint, as in game.
	wxString replacement;

	for( const auto& match : pEntity->GetHandTextureMatches() )
	{
		if( match.iTexture == iTexture && !match.resolved.empty() )
		{
			replacement = "hands: " + wxString::FromUTF8( match.resolved );
			break;
		}
	}

	if( replacement.empty() && pEntity->GetWeaponPaint() != 0 )
	{
		for( const auto& paint : pEntity->GetWeaponPaints() )
		{
			if( paint.iId != pEntity->GetWeaponPaint() )
				continue;

			for( const auto& paintTexture : paint.textures )
			{
				if( paintTexture.iIndex == iTexture && !paintTexture.resolved.empty() )
					replacement = wxString::Format( "weapon paint %d: ", paint.iId ) + wxString::FromUTF8( paintTexture.resolved );
			}
		}
	}

	if( !replacement.empty() )
	{
		info += "Replaced by " + replacement + "\n";

		if( texture.flags & STUDIO_NF_MASKED )
			info += "  Masked: the replacement keeps the model texture's cut-out pixels transparent\n";
	}

	if( info.empty() )
		info = "Nothing CSO specific.";

	m_pTextureInfo->SetValue( info );

	m_bUpdating = true;

	const int iPreview = pEntity->GetEnvMapPreview( iTexture );

	if( iPreview == CStudioModelEntity::ENVMAP_PREVIEW_OFF )
		m_pEnvMapPreview->SetSelection( ENVMAP_CHOICE_OWN );
	else if( iPreview == CStudioModelEntity::ENVMAP_PREVIEW_NONE )
		m_pEnvMapPreview->SetSelection( ENVMAP_CHOICE_NONE );
	else
		m_pEnvMapPreview->SetSelection( ENVMAP_CHOICE_FIRST_ID + iPreview );

	const studiomdl::TextureUVConfig uvCfg = pModel->GetTextureUVConfig( iTexture );
	m_pUVScrollU->SetValue( uvCfg.flUScrollSpeed );
	m_pUVScrollV->SetValue( uvCfg.flVScrollSpeed );

	m_bUpdating = false;
}

void CCSOTexturesPanel::RefreshScrollBodyParts()
{
	m_bUpdating = true;

	const int iOldSelection = m_pScrollBodyPart->GetSelection();

	m_pScrollBodyPart->Clear();

	auto pEntity = GetEntity();

	if( pEntity && pEntity->GetModel() )
	{
		const studiohdr_t* const pHdr = pEntity->GetModel()->GetStudioHeader();

		const int iCount = std::min( pHdr->numbodyparts, studiomdl::MAX_UVSCROLL_BODYPARTS );

		for( int i = 0; i < iCount; ++i )
		{
			const auto scroll = pEntity->GetBodyPartUVScroll( i );

			wxString label = wxString::Format( "%d: %s", i, pHdr->GetBodypart( i )->name );

			if( scroll.iU != 0 || scroll.iV != 0 )
				label += " *";

			m_pScrollBodyPart->Append( label );
		}

		if( iCount > 0 )
		{
			int iSelect = iOldSelection;

			//Start on the first scrolled bodypart.
			if( iSelect < 0 || iSelect >= iCount )
			{
				iSelect = 0;

				for( int i = 0; i < iCount; ++i )
				{
					const auto scroll = pEntity->GetBodyPartUVScroll( i );

					if( scroll.iU != 0 || scroll.iV != 0 )
					{
						iSelect = i;
						break;
					}
				}
			}

			m_pScrollBodyPart->SetSelection( iSelect );
		}
	}

	m_bUpdating = false;

	UpdateScrollControls();
}

void CCSOTexturesPanel::UpdateScrollControls()
{
	m_bUpdating = true;

	auto pEntity = GetEntity();

	const int iBodyPart = m_pScrollBodyPart->GetSelection();

	const bool bValid = pEntity && iBodyPart != wxNOT_FOUND;

	m_pScrollBodyPart->Enable( pEntity != nullptr && m_pScrollBodyPart->GetCount() > 0 );
	m_pScrollU->Enable( bValid );
	m_pScrollV->Enable( bValid );

	if( !bValid )
	{
		m_pScrollU->SetValue( 0 );
		m_pScrollV->SetValue( 0 );
		m_pScrollInfo->SetLabelText( wxEmptyString );
		m_bUpdating = false;
		return;
	}

	const auto scroll = pEntity->GetBodyPartUVScroll( iBodyPart );

	m_pScrollU->SetValue( scroll.iU );
	m_pScrollV->SetValue( scroll.iV );

	wxString info;

	if( scroll.iU != 0 || scroll.iV != 0 )
	{
		info = wxString::Format( "%.2f, %.2f textures per second", scroll.iU / 255.0, scroll.iV / 255.0 );

		//The offset is frac(time) * speed / 255: it goes back to 0 every second.
		if( scroll.iU % 255 != 0 || scroll.iV % 255 != 0 )
			info += " (jumps back each second, as in game)";
	}
	else
		info = "Not scrolled";

	if( const auto& note = pEntity->GetBodyPartUVScrollNote( iBodyPart ); !note.empty() )
		info += "\n" + wxString::FromUTF8( note );

	m_pScrollInfo->SetLabelText( info );
	m_pScrollInfo->Wrap( CHOICE_WIDTH + 60 );

	m_bUpdating = false;
}

void CCSOTexturesPanel::OnTextureChanged( wxCommandEvent& event )
{
	if( m_bUpdating )
		return;

	SetTexture( m_pTexture->GetSelection() );
}

void CCSOTexturesPanel::OnScaleChanged( wxCommandEvent& event )
{
	SetScale( m_pScaleTextureView->GetValue(), false );
}

void CCSOTexturesPanel::OnEnvMapPreviewChanged( wxCommandEvent& event )
{
	if( m_bUpdating )
		return;

	auto pEntity = GetEntity();
	const int iTexture = m_pTexture->GetSelection();

	if( !pEntity || iTexture == wxNOT_FOUND )
		return;

	const int iChoice = m_pEnvMapPreview->GetSelection();

	int iPreview = CStudioModelEntity::ENVMAP_PREVIEW_OFF;

	if( iChoice == ENVMAP_CHOICE_NONE )
		iPreview = CStudioModelEntity::ENVMAP_PREVIEW_NONE;
	else if( iChoice >= ENVMAP_CHOICE_FIRST_ID )
		iPreview = iChoice - ENVMAP_CHOICE_FIRST_ID;

	pEntity->SetEnvMapPreview( iTexture, iPreview );

	MarkChanged();
}

void CCSOTexturesPanel::OnUVScrollChanged( wxSpinDoubleEvent& event )
{
	if( m_bUpdating )
		return;

	auto pEntity = GetEntity();
	const int iTexture = m_pTexture->GetSelection();

	if( !pEntity || !pEntity->GetModel() || iTexture == wxNOT_FOUND )
		return;

	pEntity->GetModel()->SetTextureUVScroll( iTexture,
		static_cast<float>( m_pUVScrollU->GetValue() ),
		static_cast<float>( m_pUVScrollV->GetValue() ) );

	MarkChanged();
}

void CCSOTexturesPanel::OnScrollBodyPartChanged( wxCommandEvent& event )
{
	if( m_bUpdating )
		return;

	UpdateScrollControls();
}

void CCSOTexturesPanel::OnScrollSpeedChanged( wxSpinEvent& event )
{
	if( m_bUpdating )
		return;

	auto pEntity = GetEntity();

	const int iBodyPart = m_pScrollBodyPart->GetSelection();

	if( !pEntity || iBodyPart == wxNOT_FOUND )
		return;

	pEntity->SetBodyPartUVScroll( iBodyPart, m_pScrollU->GetValue(), m_pScrollV->GetValue() );

	MarkChanged();

	RefreshScrollBodyParts();
}
}
