#include <algorithm>
#include <filesystem>
#include <vector>

#include <wx/arrstr.h>
#include <wx/button.h>
#include <wx/choice.h>
#include <wx/gbsizer.h>
#include <wx/statbox.h>
#include <wx/stattext.h>
#include <wx/textctrl.h>

#include "shared/studiomodel/CStudioModel.h"
#include "game/entity/CStudioModelEntity.h"

#include "../CModelViewerApp.h"
#include "../../CHLMVState.h"

#include "CWeaponPanel.h"

namespace hlmv
{
namespace
{
//A fixed width: long labels are shown in full when the list is opened.
constexpr int CHOICE_WIDTH = 260;

const char* const GAME_ID = "gameId";

using ClientVariable = CStudioModelEntity::ClientVariable;

bool IsGameId( const ClientVariable& variable )
{
	return variable.name == GAME_ID && variable.model.empty();
}

std::string FileName( const std::string& path )
{
	return path.substr( path.find_last_of( "/\\" ) + 1 );
}

//"name (value)", or the one of them there is.
std::string Describe( const ClientVariable::Choice& choice )
{
	return choice.name.empty() ? choice.ToString() : choice.name + " (" + choice.ToString() + ")";
}

std::string MarkEdited( const std::string& text, const bool bEdited )
{
	return bEdited ? text + " *" : text;
}

void Fill( wxChoice* pChoice, const std::vector<std::string>& texts, const int iSelection, const bool bEnabled )
{
	wxArrayString items;

	for( const auto& text : texts )
		items.Add( wxString::FromUTF8( text ) );

	pChoice->Set( items );
	pChoice->SetSelection( iSelection );
	pChoice->Enable( bEnabled );
}

//The models that declare variables: the main one ("") first.
std::vector<std::string> GetVariableModels( const std::vector<ClientVariable>& variables )
{
	std::vector<std::string> models{ std::string() };

	for( const auto& variable : variables )
	{
		if( std::find( models.begin(), models.end(), variable.model ) == models.end() )
			models.push_back( variable.model );
	}

	return models;
}

//Indices of a model's variables, without the weapon id (it has a dropdown of its own).
std::vector<size_t> GetModelVariables( const std::vector<ClientVariable>& variables, const std::string& model )
{
	std::vector<size_t> indices;

	for( size_t i = 0; i < variables.size(); ++i )
	{
		if( variables[ i ].model == model && !IsGameId( variables[ i ] ) )
			indices.push_back( i );
	}

	return indices;
}
}

CWeaponPanel::CWeaponPanel( wxWindow* pParent, CModelViewerApp* const pHLMV )
	: CBaseControlPanel( pParent, "Weapon State", pHLMV )
{
	const auto makeBox = [ this ]( const wxString& title )
	{
		return new wxStaticBoxSizer( wxVERTICAL, GetElementParent(), title );
	};

	const auto addRow = []( wxStaticBoxSizer* pBox, wxGridBagSizer* pGrid, const int iRow, const wxString& label )
	{
		wxWindow* const pBoxWindow = pBox->GetStaticBox();
		auto pChoice = new wxChoice( pBoxWindow, wxID_ANY, wxDefaultPosition, wxSize( pBoxWindow->FromDIP( CHOICE_WIDTH ), -1 ) );

		pGrid->Add( new wxStaticText( pBoxWindow, wxID_ANY, label ), wxGBPosition( iRow, 0 ), wxDefaultSpan, wxALIGN_CENTER_VERTICAL );
		pGrid->Add( pChoice, wxGBPosition( iRow, 1 ) );

		return pChoice;
	};

	auto pWeaponBox = makeBox( "Weapon" );
	auto pWeaponGrid = new wxGridBagSizer( 4, 4 );

	m_pVariant = addRow( pWeaponBox, pWeaponGrid, 0, "Variant:" );
	m_pVariant->SetToolTip( "A model name without a file of its own, drawn with this model. Its textures are renamed to <prefix><texture name>\n"
		"in models/texture/ (a missing file keeps the texture); it can have settings of its own." );
	m_pVariant->Bind( wxEVT_CHOICE, &CWeaponPanel::OnVariantChanged, this );

	m_pGameId = addRow( pWeaponBox, pWeaponGrid, 1, "In-game:" );
	m_pGameId->SetToolTip( "The weapon using the model (Item.csv InGameID). Events and effects can depend on it, and the weapon paints do." );
	m_pGameId->Bind( wxEVT_CHOICE, &CWeaponPanel::OnGameIdChanged, this );

	pWeaponBox->Add( pWeaponGrid, wxSizerFlags().Border() );

	auto pVariableBox = makeBox( "Variables" );
	wxWindow* const pVariableWindow = pVariableBox->GetStaticBox();
	auto pVariableGrid = new wxGridBagSizer( 4, 4 );

	m_pModel = addRow( pVariableBox, pVariableGrid, 0, "Model:" );
	m_pModel->SetToolTip( "The model that has the variable: the weapon, a view model part or an attached model." );
	m_pModel->Bind( wxEVT_CHOICE, &CWeaponPanel::OnModelChanged, this );

	m_pVariable = addRow( pVariableBox, pVariableGrid, 1, "Variable:" );
	m_pVariable->SetToolTip( "What the game's code knows about the weapon when it plays events and effects: its mode, ammo, random rolls...\n"
		"* = a value is picked instead of Auto." );
	m_pVariable->Bind( wxEVT_CHOICE, &CWeaponPanel::OnVariableChanged, this );

	m_pValue = addRow( pVariableBox, pVariableGrid, 2, "Value:" );
	m_pValue->SetToolTip( "Auto: by the current sequence if the data has a rule for it, else the default." );
	m_pValue->Bind( wxEVT_CHOICE, &CWeaponPanel::OnValueChanged, this );

	m_pResetAll = new wxButton( pVariableWindow, wxID_ANY, "Reset all" );
	m_pResetAll->SetToolTip( "Sets every variable of every model back to Auto." );
	m_pResetAll->Bind( wxEVT_BUTTON, &CWeaponPanel::OnResetAll, this );
	pVariableGrid->Add( m_pResetAll, wxGBPosition( 3, 1 ) );

	m_pNote = new wxTextCtrl( pVariableWindow, wxID_ANY, wxEmptyString, wxDefaultPosition, pVariableWindow->FromDIP( wxSize( 320, 60 ) ),
		wxTE_MULTILINE | wxTE_READONLY );

	auto pVariableRow = new wxBoxSizer( wxHORIZONTAL );
	pVariableRow->Add( pVariableGrid, wxSizerFlags().Border() );
	pVariableRow->Add( m_pNote, wxSizerFlags( 1 ).Expand().Border() );
	pVariableBox->Add( pVariableRow, wxSizerFlags( 1 ).Expand() );

	auto pBoxes = new wxBoxSizer( wxHORIZONTAL );
	pBoxes->Add( pWeaponBox, wxSizerFlags().Border() );
	pBoxes->Add( pVariableBox, wxSizerFlags( 1 ).Expand().Border() );

	GetMainSizer()->Add( pBoxes, wxSizerFlags( 1 ).Expand() );
}

void CWeaponPanel::InitializeUI()
{
	m_SelectedModel.clear();
	m_SelectedVariable.clear();

	UpdateWeapon();
	UpdateVariables();
}

void CWeaponPanel::PanelActivated()
{
	//The view model parts tab can add models with variables.
	UpdateVariables();
}

void CWeaponPanel::UpdateWeapon()
{
	const auto pEntity = m_pHLMV->GetState()->GetEntity();

	std::vector<std::string> variants;

	if( pEntity && pEntity->GetModel() )
	{
		variants.push_back( std::filesystem::u8path( pEntity->GetModel()->GetFileName() ).filename().u8string() );

		for( const auto& variant : pEntity->GetEngineSkinModels() )
			variants.push_back( variant.label );
	}
	else
		variants.push_back( "None" );

	Fill( m_pVariant, variants, pEntity ? pEntity->GetEngineSkinModel() + 1 : 0, variants.size() > 1 );

	std::vector<std::string> ids;
	int iSelected = 0;

	if( pEntity )
	{
		for( const auto& variable : pEntity->GetClientVariables() )
		{
			if( !IsGameId( variable ) )
				continue;

			for( const auto& choice : variable.values )
				ids.push_back( Describe( choice ) );

			iSelected = variable.iPicked >= 0 ? variable.iPicked : static_cast<int>( variable.uiDefault );
		}
	}

	if( ids.empty() )
		ids.push_back( "None (no weapon ids)" );

	Fill( m_pGameId, ids, iSelected, ids.size() > 1 );
}

void CWeaponPanel::UpdateVariables()
{
	static const std::vector<ClientVariable> NO_VARIABLES;

	const auto pEntity = m_pHLMV->GetState()->GetEntity();
	const auto& variables = pEntity ? pEntity->GetClientVariables() : NO_VARIABLES;

	//Models.
	const auto models = GetVariableModels( variables );

	int iModel = static_cast<int>( std::find( models.begin(), models.end(), m_SelectedModel ) - models.begin() );

	if( static_cast<size_t>( iModel ) >= models.size() )
		iModel = 0;

	m_SelectedModel = models[ static_cast<size_t>( iModel ) ];

	const auto isEdited = [ & ]( const size_t uiVariable ) { return variables[ uiVariable ].iPicked >= 0; };

	bool bAnyEdited = false;
	std::vector<std::string> modelTexts;

	for( const auto& model : models )
	{
		const auto indices = GetModelVariables( variables, model );
		const bool bEdited = std::any_of( indices.begin(), indices.end(), isEdited );

		bAnyEdited = bAnyEdited || bEdited;

		std::string text = FileName( model );

		if( model.empty() )
			text = pEntity && pEntity->GetModel() ? std::filesystem::u8path( pEntity->GetModel()->GetFileName() ).filename().u8string() : "None";

		modelTexts.push_back( MarkEdited( text, bEdited ) );
	}

	Fill( m_pModel, modelTexts, iModel, models.size() > 1 );
	m_pResetAll->Enable( bAnyEdited );

	//Its variables.
	const auto indices = GetModelVariables( variables, m_SelectedModel );

	if( indices.empty() )
	{
		m_SelectedVariable.clear();
		Fill( m_pVariable, { "None (no variables)" }, 0, false );
		Fill( m_pValue, { "" }, 0, false );
		m_pNote->ChangeValue( wxEmptyString );
		return;
	}

	int iVariable = 0;
	std::vector<std::string> names;

	for( size_t i = 0; i < indices.size(); ++i )
	{
		if( variables[ indices[ i ] ].name == m_SelectedVariable )
			iVariable = static_cast<int>( i );

		names.push_back( MarkEdited( variables[ indices[ i ] ].name, isEdited( indices[ i ] ) ) );
	}

	Fill( m_pVariable, names, iVariable, indices.size() > 1 );

	const auto& variable = variables[ indices[ static_cast<size_t>( iVariable ) ] ];

	m_SelectedVariable = variable.name;

	//Its values.
	std::vector<std::string> values;
	const std::string defaultText = Describe( variable.values[ variable.uiDefault ] );

	values.push_back( variable.bySequence.empty() ? "Auto (" + defaultText + ")" : "Auto (by sequence, else " + defaultText + ")" );

	for( const auto& choice : variable.values )
		values.push_back( Describe( choice ) );

	//A single value that Auto gives anyway is no choice.
	Fill( m_pValue, values, variable.iPicked + 1, variable.values.size() > 1 || !variable.bySequence.empty() );

	m_pNote->ChangeValue( wxString::FromUTF8( variable.note ) );
}

void CWeaponPanel::OnVariantChanged( wxCommandEvent& event )
{
	if( const auto pEntity = m_pHLMV->GetState()->GetEntity(); pEntity )
		pEntity->SetEngineSkinModel( m_pVariant->GetSelection() - 1 );

	UpdateWeapon();
	UpdateVariables();
}

void CWeaponPanel::OnGameIdChanged( wxCommandEvent& event )
{
	const auto pEntity = m_pHLMV->GetState()->GetEntity();

	if( !pEntity )
		return;

	const auto& variables = pEntity->GetClientVariables();

	if( const auto it = std::find_if( variables.begin(), variables.end(), IsGameId ); it != variables.end() )
		pEntity->SetClientVariablePick( static_cast<size_t>( it - variables.begin() ), m_pGameId->GetSelection() );
}

void CWeaponPanel::OnModelChanged( wxCommandEvent& event )
{
	if( const auto pEntity = m_pHLMV->GetState()->GetEntity(); pEntity )
	{
		const auto models = GetVariableModels( pEntity->GetClientVariables() );

		if( const int iModel = m_pModel->GetSelection(); iModel >= 0 && static_cast<size_t>( iModel ) < models.size() )
			m_SelectedModel = models[ static_cast<size_t>( iModel ) ];
	}

	UpdateVariables();
}

void CWeaponPanel::OnVariableChanged( wxCommandEvent& event )
{
	if( const auto pEntity = m_pHLMV->GetState()->GetEntity(); pEntity )
	{
		const auto indices = GetModelVariables( pEntity->GetClientVariables(), m_SelectedModel );

		if( const int iVariable = m_pVariable->GetSelection(); iVariable >= 0 && static_cast<size_t>( iVariable ) < indices.size() )
			m_SelectedVariable = pEntity->GetClientVariables()[ indices[ static_cast<size_t>( iVariable ) ] ].name;
	}

	UpdateVariables();
}

void CWeaponPanel::OnValueChanged( wxCommandEvent& event )
{
	if( const auto pEntity = m_pHLMV->GetState()->GetEntity(); pEntity )
	{
		const auto indices = GetModelVariables( pEntity->GetClientVariables(), m_SelectedModel );

		if( const int iVariable = m_pVariable->GetSelection(); iVariable >= 0 && static_cast<size_t>( iVariable ) < indices.size() )
			pEntity->SetClientVariablePick( indices[ static_cast<size_t>( iVariable ) ], m_pValue->GetSelection() - 1 );
	}

	//The "*" marks.
	UpdateVariables();
}

void CWeaponPanel::OnResetAll( wxCommandEvent& event )
{
	if( const auto pEntity = m_pHLMV->GetState()->GetEntity(); pEntity )
	{
		for( size_t i = 0; i < pEntity->GetClientVariables().size(); ++i )
		{
			if( !IsGameId( pEntity->GetClientVariables()[ i ] ) )
				pEntity->SetClientVariablePick( i, -1 );
		}
	}

	UpdateVariables();
}
}
