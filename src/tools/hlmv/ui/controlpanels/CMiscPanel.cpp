#include <algorithm>
#include <cstdio>
#include <cstring>
#include <filesystem>

#include <wx/sizer.h>
#include <wx/gbsizer.h>
#include <wx/arrstr.h>
#include <wx/checkbox.h>
#include <wx/choice.h>
#include <wx/stattext.h>
#include <wx/scrolwin.h>
#include <wx/settings.h>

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

//Data column choices: a fixed width so long labels (shown in full when opened, and in the tooltips) keep columns narrow.
const wxSize CHOICE_SIZE( 260, -1 );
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

	m_pGunSmoke = new wxCheckBox( pElemParent, wxID_ANY, "Gun Smoke" );
	m_pGunSmoke->SetToolTip(
		"The viewer's gunsmoke cvar, the game's client command \"gunsmoke\" (a toggle, off at every start).\n"
		"While on, the fire handlers make their smoke puffs at the muzzle events (\"smoke\" in the client data).\n"
		"Greyed when the model's client data has no smoke." );
	m_pGunSmoke->Bind( wxEVT_CHECKBOX, &CMiscPanel::OnGunSmokeChanged, this );

	auto sizer = new wxGridBagSizer( 4, 4 );

	int iRow = 0;

	sizer->Add( new wxStaticText( pElemParent, wxID_ANY, "Bone scaling:" ), wxGBPosition( iRow, 0 ), wxDefaultSpan, wxALIGN_CENTER_VERTICAL );
	sizer->Add( m_pBoneScaling, wxGBPosition( iRow++, 1 ), wxDefaultSpan, wxEXPAND );

	sizer->Add( m_pLeftHandView, wxGBPosition( iRow++, 0 ), wxGBSpan( 1, 2 ), wxALIGN_CENTER_VERTICAL );
	sizer->Add( m_pGunSmoke, wxGBPosition( iRow++, 0 ), wxGBSpan( 1, 2 ), wxALIGN_CENTER_VERTICAL );

	//The settings, then the data columns side by side: the notebook's height is fixed, each column scrolls on its own.
	auto columns = new wxBoxSizer( wxHORIZONTAL );

	columns->Add( sizer, wxSizerFlags().Border() );

	m_pClientColumn = CreateDataColumn( m_pClientGrid );
	m_pEngineColumn = CreateDataColumn( m_pEngineGrid );
	m_pServerColumn = CreateDataColumn( m_pServerGrid );

	for( auto pColumn : { m_pClientColumn, m_pEngineColumn, m_pServerColumn } )
		columns->Add( pColumn, wxSizerFlags().Expand().Border( wxLEFT | wxTOP | wxBOTTOM ) );

	GetMainSizer()->Add( columns, wxSizerFlags( 1 ).Expand() );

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
	//A new model starts at its first variable.
	m_iClientVariable = 0;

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
	UpdateFireState();
}

wxScrolledWindow* CMiscPanel::CreateDataColumn( wxFlexGridSizer*& pGrid )
{
	auto pColumn = new wxScrolledWindow( GetElementParent(), wxID_ANY, wxDefaultPosition, wxDefaultSize, wxVSCROLL | wxBORDER_THEME );
	pColumn->SetScrollRate( 0, 10 );

	pGrid = nullptr;

	pColumn->SetSizer( new wxBoxSizer( wxVERTICAL ) );

	return pColumn;
}

void CMiscPanel::BeginDataColumn( wxScrolledWindow* pColumn, wxFlexGridSizer*& pGrid, const wxString& heading )
{
	//Heading above a new grid of rows (label, choice).
	auto pSizer = pColumn->GetSizer();
	pSizer->Clear( true );

	pSizer->Add( new wxStaticText( pColumn, wxID_ANY, heading ), wxSizerFlags().Border() );

	pGrid = new wxFlexGridSizer( 2, 4, 4 );
	pSizer->Add( pGrid, wxSizerFlags().Border( wxLEFT | wxRIGHT | wxBOTTOM ) );
}

void CMiscPanel::EndDataColumn( wxScrolledWindow* pColumn )
{
	//Width: the content and the vertical scroll bar; height: whatever the tab gives (the column scrolls).
	const wxSize content = pColumn->GetSizer()->GetMinSize();
	const int iScrollBar = wxSystemSettings::GetMetric( wxSYS_VSCROLL_X, pColumn );

	pColumn->SetMinSize( wxSize( content.GetWidth() + iScrollBar + 4, 40 ) );
	pColumn->FitInside();
	pColumn->Layout();
}

void CMiscPanel::UpdateFireState()
{
	UpdateClientData();
	UpdateEngineData();
	UpdateServerData();

	GetMainSizer()->Layout();
	GetElementParent()->Layout();
	FitInside();
}

void CMiscPanel::UpdateClientData()
{
	wxScrolledWindow* const pParent = m_pClientColumn;

	auto pEntity = m_pHLMV->GetState()->GetEntity();

	//Always shown; what does not apply to the model is greyed out.
	BeginDataColumn( pParent, m_pClientGrid, "Client data (client.dll): weapon and fire state" );

	const auto addRow = [ & ]( const wxString& name, wxChoice* pChoice, bool bEnabled )
	{
		auto pLabel = new wxStaticText( pParent, wxID_ANY, name + ":" );

		pLabel->Enable( bEnabled );
		pChoice->Enable( bEnabled );

		m_pClientGrid->Add( pLabel, wxSizerFlags().CenterVertical() );
		m_pClientGrid->Add( pChoice );
	};

	const auto describe = []( const std::string& label, const std::string& value )
	{
		return label.empty() ? value : label + " (" + value + ")";
	};

	static const std::vector<CStudioModelEntity::ClientVariable> NO_VARIABLES;

	const auto& variables = pEntity ? pEntity->GetClientVariables() : NO_VARIABLES;

	const auto addNoneRow = [ & ]( const wxString& name, const wxString& text )
	{
		wxArrayString none;
		none.Add( text );

		auto pChoice = new wxChoice( pParent, wxID_ANY, wxDefaultPosition, CHOICE_SIZE, none );
		pChoice->SetSelection( 0 );

		addRow( name, pChoice, false );
	};

	//The value choice of a variable: "Auto (...)" then its values; a random roll is shown, not settable.
	const auto addValueRow = [ & ]( const size_t uiVariable, const wxString& name )
	{
		const auto& variable = variables[ uiVariable ];

		if( variable.bRandom )
		{
			addNoneRow( name, wxString::Format( "Random %d - %d, per shot", variable.iRandomMin, variable.iRandomMax ) );
			return;
		}

		//The default by its label when it is one of the values.
		std::string defaultText = variable.defaultValue.ToString();

		for( const auto& choice : variable.values )
		{
			if( choice.value == variable.defaultValue )
			{
				defaultText = describe( choice.label, defaultText );
				break;
			}
		}

		wxArrayString choices;
		choices.Add( variable.bySequence.empty()
			? wxString::Format( "Auto (%s)", wxString::FromUTF8( defaultText ) )
			: wxString::Format( "Auto (by sequence, else %s)", wxString::FromUTF8( defaultText ) ) );

		for( const auto& choice : variable.values )
			choices.Add( wxString::FromUTF8( describe( choice.label, choice.value.ToString() ) ) );

		auto pChoice = new wxChoice( pParent, wxID_ANY, wxDefaultPosition, CHOICE_SIZE, choices );
		pChoice->SetSelection( variable.iPicked + 1 );

		if( !variable.note.empty() )
			pChoice->SetToolTip( wxString::FromUTF8( variable.note ) );

		const bool bWeaponId = variable.name == "weaponId";

		pChoice->Bind( wxEVT_CHOICE, [ this, uiVariable, pChoice, bWeaponId ]( wxCommandEvent& )
		{
			if( auto pEntity = m_pHLMV->GetState()->GetEntity(); pEntity )
				pEntity->SetClientVariablePick( uiVariable, pChoice->GetSelection() - 1 );

			//The weapon id may pick the skin model: show it (rebuilt after this handler returns).
			if( bWeaponId )
				CallAfter( [ this ]() { UpdateEngineData(); Layout(); } );
		} );

		//Nothing to pick between (no values, or a single one that is the default anyway): greyed out.
		const bool bSettable = !variable.values.empty()
			&& !( variable.values.size() == 1 && variable.values.front().value == variable.defaultValue && variable.bySequence.empty() );

		addRow( name, pChoice, bSettable );
	};

	//The built-in weapon id choice (from the json's "weaponIds") comes first; without one, a greyed out row.
	std::vector<size_t> others;
	bool bWeapon = false;

	for( size_t uiVariable = 0; uiVariable < variables.size(); ++uiVariable )
	{
		if( variables[ uiVariable ].name == "weaponId" )
		{
			addValueRow( uiVariable, "Weapon" );
			bWeapon = true;
		}
		else
			others.push_back( uiVariable );
	}

	if( !bWeapon )
		addNoneRow( "Weapon", "None (no weapon ids in the client data)" );

	//The other variables like a model's body parts: pick one, then its value.
	if( others.empty() )
	{
		addNoneRow( "Variable", "None (no variables in the client data)" );
		addNoneRow( "Value", wxString() );
	}
	else
	{
		if( m_iClientVariable < 0 || static_cast<size_t>( m_iClientVariable ) >= others.size() )
			m_iClientVariable = 0;

		const size_t uiSelected = others[ static_cast<size_t>( m_iClientVariable ) ];

		wxArrayString names;

		for( const size_t uiVariable : others )
		{
			const auto& variable = variables[ uiVariable ];
			names.Add( wxString::FromUTF8( variable.name ) + ( variable.bRandom ? " (random)" : "" ) );
		}

		auto pVariable = new wxChoice( pParent, wxID_ANY, wxDefaultPosition, CHOICE_SIZE, names );
		pVariable->SetSelection( m_iClientVariable );
		pVariable->SetToolTip( "The fire handler's inputs from the client json's \"variables\" (event args, random rolls, the weapon's "
			"mode): pick one to see or set its value." );

		pVariable->Bind( wxEVT_CHOICE, [ this, pVariable ]( wxCommandEvent& )
		{
			m_iClientVariable = pVariable->GetSelection();

			//Rebuilt after this handler returns.
			CallAfter( [ this ]() { UpdateClientData(); Layout(); } );
		} );

		addRow( "Variable", pVariable, others.size() > 1 );
		addValueRow( uiSelected, "Value" );

		//The selected variable's note, as the tooltips are easy to miss.
		if( const auto& note = variables[ uiSelected ].note; !note.empty() )
		{
			auto pNote = new wxStaticText( pParent, wxID_ANY, wxString::FromUTF8( note ) );
			pNote->Enable( false );
			pNote->Wrap( CHOICE_SIZE.GetWidth() );

			m_pClientGrid->AddSpacer( 0 );
			m_pClientGrid->Add( pNote );
		}
	}

	EndDataColumn( pParent );
}

void CMiscPanel::UpdateEngineData()
{
	wxScrolledWindow* const pParent = m_pEngineColumn;

	auto pEntity = m_pHLMV->GetState()->GetEntity();

	//Engine data (hw.dll): the skin models drawn with this model. Always shown, greyed out without any.
	BeginDataColumn( pParent, m_pEngineGrid, "Engine data (hw.dll)" );

	static const std::vector<CStudioModelEntity::EngineSkinModel> NO_SKINS;

	const auto& skins = pEntity ? pEntity->GetEngineSkinModels() : NO_SKINS;

	wxArrayString choices;
	choices.Add( skins.empty() ? wxString( "None (no skin models in the engine data)" ) : wxString( "None (this model's textures)" ) );

	for( const auto& skin : skins )
		choices.Add( wxString::FromUTF8( skin.label ) );

	auto pChoice = new wxChoice( pParent, wxID_ANY, wxDefaultPosition, CHOICE_SIZE, choices );
	pChoice->SetSelection( pEntity && !skins.empty() ? pEntity->GetEngineSkinModel() + 1 : 0 );
	pChoice->SetToolTip( "hw.dll's skin model table: a model name without a file of its own, drawn with this model and its "
		"textures renamed to <prefix><texture name> in models/texture/ (a missing file keeps the texture). "
		"Picking a weapon id the table lists picks its skin model." );

	pChoice->Bind( wxEVT_CHOICE, [ this, pChoice ]( wxCommandEvent& )
	{
		if( auto pEntity = m_pHLMV->GetState()->GetEntity(); pEntity )
			pEntity->SetEngineSkinModel( pChoice->GetSelection() - 1 );
	} );

	auto pLabel = new wxStaticText( pParent, wxID_ANY, "Skin model:" );
	pLabel->Enable( !skins.empty() );
	pChoice->Enable( !skins.empty() );

	m_pEngineGrid->Add( pLabel, wxSizerFlags().CenterVertical() );
	m_pEngineGrid->Add( pChoice );

	EndDataColumn( pParent );
}

void CMiscPanel::UpdateServerData()
{
	wxScrolledWindow* const pParent = m_pServerColumn;

	auto pEntity = m_pHLMV->GetState()->GetEntity();

	//Server data (mp.dll, <stem>.server.json): the sequence effects it adds to the client's list, one row each (read only).
	BeginDataColumn( pParent, m_pServerGrid, "Server data (mp.dll): sequence sounds" );

	const wxString tooltip = pEntity && !pEntity->GetServerConfigFile().empty()
		? wxString::FromUTF8( pEntity->GetServerConfigFile() + "\n\n" + pEntity->GetServerConfigSource() )
		: wxString();

	const auto addRow = [ & ]( const wxString& name, const wxString& value, bool bEnabled )
	{
		auto pLabel = new wxStaticText( pParent, wxID_ANY, name );
		auto pValue = new wxStaticText( pParent, wxID_ANY, value );

		pLabel->Enable( bEnabled );
		pValue->Enable( bEnabled );
		pValue->Wrap( CHOICE_SIZE.GetWidth() );

		if( !tooltip.empty() )
		{
			pLabel->SetToolTip( tooltip );
			pValue->SetToolTip( tooltip );
		}

		m_pServerGrid->Add( pLabel );
		m_pServerGrid->Add( pValue );
	};

	bool bAny = false;

	if( pEntity )
	{
		for( const auto& effect : pEntity->GetSequenceEffects() )
		{
			if( effect.source != CStudioModelEntity::DataType::Mp )
				continue;

			std::string sequences;

			for( const auto& pattern : effect.sequencePatterns )
				sequences += ( sequences.empty() ? "" : ", " ) + pattern.ToString();

			if( effect.bEveryLoop )
				sequences += " (each loop)";

			//What each step does: the samples played, a timed repeat, or a stop.
			std::string steps;

			for( const auto& step : effect.steps )
			{
				std::string text;

				switch( step.type )
				{
				case CStudioModelEntity::ClientEffectStep::Type::Sound:
					for( const auto& sample : step.samples )
						text += ( text.empty() ? "" : " / " ) + std::filesystem::u8path( sample ).filename().u8string();
					break;

				case CStudioModelEntity::ClientEffectStep::Type::LoopSound:
				{
					text = std::filesystem::u8path( step.sample ).filename().u8string();

					if( step.flInterval > 0 )
					{
						char szInterval[ 32 ];
						snprintf( szInterval, sizeof( szInterval ), " every %g s", step.flInterval );
						text += szInterval;
					}

					break;
				}

				case CStudioModelEntity::ClientEffectStep::Type::StopSound:
					text = "stop";
					break;

				default:
					text = "(effect)";
					break;
				}

				steps += ( steps.empty() ? "" : ", " ) + text;
			}

			addRow( wxString::FromUTF8( sequences ) + ":", wxString::FromUTF8( steps ), true );
			bAny = true;
		}
	}

	if( !bAny )
		addRow( "Sounds:", pEntity && !pEntity->GetServerConfigFile().empty()
			? "None (no sequence effects in the server data)" : "None (no server data for this model)", false );

	EndDataColumn( pParent );
}

void CMiscPanel::UpdateLeftHandView()
{
	//Checked shows the effective hand: anything but a mirrored (right handed) model is the left hand.
	const bool bLeft = !m_pHLMV->GetState()->IsModelFlipped();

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
