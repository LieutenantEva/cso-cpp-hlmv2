#ifndef CMAINWINDOW_H
#define CMAINWINDOW_H

#include "wxHLMV.h"

#include <wx/dnd.h>

#include "../settings/CHLMVSettings.h"
#include "../CHLMVState.h"

#include "wx/utility/CwxRecentFiles.h"
#include "common/CwxBaseFrame.h"

namespace hlmv
{
class CModelViewerApp;
class CMainPanel;
class CMainWindow;

class CModelDropTarget final : public wxFileDropTarget
{
public:
	CModelDropTarget( CMainWindow* const pMainWindow )
		: m_pMainWindow( pMainWindow )
	{
	}

	bool OnDropFiles( wxCoord x, wxCoord y, const wxArrayString& filenames ) override final;

private:
	CMainWindow* const m_pMainWindow;
};

class CMainWindow final : public ui::CwxBaseFrame
{
public:
	CMainWindow( CModelViewerApp* const pHLMV );
	~CMainWindow();

	const CModelViewerApp* GetHLMV() const { return m_pHLMV; }
	CModelViewerApp* GetHLMV() { return m_pHLMV; }

	void RunFrame();

	void SaveWindowSettings();

	bool LoadModel( const wxString& szFilename );
	bool PromptLoadModel();

	/**
	*	Loads a model stored in the game archives of the active CSO install configuration.
	*	@param szArchivePath Archive path, e.g. "estrike/models/v_ak47.mdl".
	*/
	bool LoadModelFromArchives( const std::string& szArchivePath );
	bool PromptLoadModelFromArchives();

	bool SaveModel( const wxString& szFilename, bool correctSequenceGroupFileNames );
	bool PromptSaveModel();

	bool LoadBackgroundTexture( const wxString& szFilename );
	bool PromptLoadBackgroundTexture();

	void UnloadBackgroundTexture();

	bool LoadGroundTexture( const wxString& szFilename );
	bool PromptLoadGroundTexture();

	void UnloadGroundTexture();

	void SaveUVMap( const wxString& szFilename, const int iTexture );

	void CenterView();

	void SaveView();

	void RestoreView();

	void TakeScreenshot();

	void DumpModelInfo();

	bool OnDropFiles( wxCoord x, wxCoord y, const wxArrayString& filenames );

private:
	wxDECLARE_EVENT_TABLE();

	/**
	*	Asks whether to drop the changes made to the model (edits, and CSO live tweaks).
	*	@param bReload The question is about reloading the model, not loading another.
	*/
	bool ShowUnsavedWarning( bool bReload = false );

	void LoadModel( wxCommandEvent& event );

	void LoadModelRelativeToCurrent(bool next);

	//Previous / next model in the archive folder of a model loaded from the game archives.
	void LoadArchiveModelRelativeToCurrent(const std::string& szArchivePath, bool next);

	void OnLoadFromArchives( wxCommandEvent& event );

	void OnLoadPreviousModel(wxCommandEvent& event);
	void OnLoadNextModel(wxCommandEvent& event);

	/**
	*	Reads the model again with everything needed to show it (texture companion, client json, view model parts,
	*	weapon paints, hands table), dropping the live tweaks. The view stays where it was.
	*/
	void OnReloadModel(wxCommandEvent& event);

	void LoadBackgroundTexture( wxCommandEvent& event );
	void LoadGroundTexture( wxCommandEvent& event );
	void UnloadGroundTexture( wxCommandEvent& event );
	void SaveModel( wxCommandEvent& event );
	void OpenRecentFile( wxCommandEvent& event );
	void OnClose( wxCloseEvent& event );
	void OnExit( wxCommandEvent& event );

	void CenterView( wxCommandEvent& event );
	void SaveView( wxCommandEvent& event );
	void RestoreView( wxCommandEvent& event );
	void TakeScreenshot( wxCommandEvent& event );
	void DumpModelInfo( wxCommandEvent& event );

	void ShowMessagesWindow( wxCommandEvent& event );
	void OnCompileModel( wxCommandEvent& event );
	void OnDecompileModel( wxCommandEvent& event );
	void OnEditQC( wxCommandEvent& event );
	void OpenOptionsDialog( wxCommandEvent& event );

	void OnAbout( wxCommandEvent& event );

	void OnMessagesWindowClosed( wxCloseEvent& event );

	void OnKeyDown(wxKeyEvent& event);

private:
	CModelViewerApp* m_pHLMV;
	CMainPanel* m_pMainPanel;

	wxMenuItem* m_pLoadPreviousModel;
	wxMenuItem* m_pLoadNextModel;
	wxMenuItem* m_pReloadModel;

	ui::CwxRecentFiles m_RecentFiles;

private:
	CMainWindow( const CMainWindow& ) = delete;
	CMainWindow& operator=( const CMainWindow& ) = delete;
};
}

#endif //CMAINWINDOW_H