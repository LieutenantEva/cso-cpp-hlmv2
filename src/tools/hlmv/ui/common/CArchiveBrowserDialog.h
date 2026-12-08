#ifndef UI_COMMON_CARCHIVEBROWSERDIALOG_H
#define UI_COMMON_CARCHIVEBROWSERDIALOG_H

#include <cstdint>
#include <string>
#include <vector>

#include "ui/wxHLMV.h"

class wxListEvent;

namespace ui
{
class CArchiveListCtrl;

/**
*	Lists the files of the mounted game archives (filesystem::CGameArchives), the ones the game can see: a name hidden by an
*	earlier package or NAR is not listed. Filter by type and by words of the path; Open returns wxID_OK with the selection.
*/
class CArchiveBrowserDialog final : public wxDialog
{
public:
	CArchiveBrowserDialog( wxWindow* pParent );
	~CArchiveBrowserDialog();

	/**
	*	@return The archive path of the chosen file ("estrike/models/v_ak47.mdl"), after ShowModal returned wxID_OK.
	*/
	const std::string& GetSelectedPath() const { return m_szSelected; }

	struct Item
	{
		std::string path;		//!< Archive path
		std::string lower;		//!< Lowercase, for filtering
		uint64_t size;
		std::string archive;	//!< File name of the archive holding it
	};

	const Item& GetFilteredItem( long lIndex ) const { return m_Items[ m_Filtered[ lIndex ] ]; }

private:
	void ApplyFilter();
	long GetSelection() const;

	void OnFilterChanged( wxCommandEvent& event );
	void OnItemActivated( wxListEvent& event );
	void OnOpen( wxCommandEvent& event );
	void OnExtract( wxCommandEvent& event );

private:
	std::vector<Item> m_Items;
	std::vector<size_t> m_Filtered;

	wxChoice* m_pType;
	wxTextCtrl* m_pFilter;
	CArchiveListCtrl* m_pList;
	wxStaticText* m_pCount;

	std::string m_szSelected;

private:
	CArchiveBrowserDialog( const CArchiveBrowserDialog& ) = delete;
	CArchiveBrowserDialog& operator=( const CArchiveBrowserDialog& ) = delete;
};
}

#endif //UI_COMMON_CARCHIVEBROWSERDIALOG_H
