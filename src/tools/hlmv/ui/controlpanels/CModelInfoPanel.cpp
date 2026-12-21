#include <wx/sizer.h>
#include <wx/textctrl.h>

#include "shared/studiomodel/CStudioModel.h"
#include "game/entity/CStudioModelEntity.h"

#include "filesystem/DataLookup.h"

#include "../CModelViewerApp.h"
#include "../../CHLMVState.h"

#include "CModelInfoPanel.h"

namespace hlmv
{
CModelInfoPanel::CModelInfoPanel( wxWindow* pParent, CModelViewerApp* const pHLMV )
	: CBaseControlPanel( pParent, "Model Info", pHLMV )
{
	wxWindow* const pElemParent = GetElementParent();

	m_pInfo = new wxTextCtrl( pElemParent, wxID_ANY, wxEmptyString, wxDefaultPosition, wxSize( 760, 165 ),
		wxTE_MULTILINE | wxTE_READONLY | wxTE_DONTWRAP );

	GetMainSizer()->Add( m_pInfo, wxSizerFlags().Expand() );
}

CModelInfoPanel::~CModelInfoPanel()
{
}

void CModelInfoPanel::InitializeUI()
{
	auto pEntity = m_pHLMV->GetState()->GetEntity();

	if( !pEntity || !pEntity->GetModel() )
	{
		m_pInfo->SetValue( "No model loaded." );
		return;
	}

	auto pModel = pEntity->GetModel();

	const std::string& fileName = pModel->GetFileName();

	wxString text;

	text += "File: " + wxString::FromUTF8( fileName ) + "\n";
	text += wxString( "Opened from: " ) + ( filesystem::IsOpenedFromArchives( fileName ) ? "the game archives (related files come from the archives only)" : "disk" ) + "\n";

	if( pModel->IsV2026() )
	{
		text += "Version: 2026\n";
	}
	else if( const studiohdr_t* const pHdr = pModel->GetStudioHeader(); pHdr )
	{
		text += wxString::Format( "Version: %d\n", pHdr->version );
	}

	if( pEntity->GetClientConfigFile().empty() )
	{
		text += "Client data: none (looked for <model>.client.json next to the model, then in data\\csomv\\clients\\)\n";
	}
	else
	{
		text += "Client data: " + wxString::FromUTF8( pEntity->GetClientConfigFile() ) + "\n";

		if( !pEntity->GetClientConfigWeapon().empty() )
			text += "  Model note: " + wxString::FromUTF8( pEntity->GetClientConfigWeapon() ) + "\n";

		if( !pEntity->GetClientConfigSource().empty() )
			text += "  Source: " + wxString::FromUTF8( pEntity->GetClientConfigSource() ) + "\n";

		text += wxString::Format( "  View model parts: %u\n", static_cast<unsigned int>( pEntity->GetViewModelPartCount() ) );
		text += wxString( "  Bodypart UV scroll: " ) + ( pEntity->HasBodyPartUVScroll() ? "yes" : "no" ) + "\n";
	}

	const auto addDataFile = [ &text ]( const char* pszName, const std::string& file, const std::string& note )
	{
		text += wxString( pszName ) + " data: " + ( file.empty() ? wxString( "none" ) : wxString::FromUTF8( file ) ) + "\n";

		if( !note.empty() )
			text += "  Source: " + wxString::FromUTF8( note ) + "\n";
	};

	addDataFile( "Server", pEntity->GetServerConfigFile(), pEntity->GetServerConfigSource() );
	addDataFile( "Engine", pEntity->GetEngineConfigFile(), pEntity->GetEngineConfigSource() );

	text += wxString( "Materials (materials/common.json, <model>.json): " ) + ( pModel->GetConfig().HasConfig() ? "found" : "none" );

	m_pInfo->SetValue( text );
}
}
