// Emacs style mode select   -*- C++ -*-
//-----------------------------------------------------------------------------
//
// Copyright (C) 2006-2026 by The Odamex Team.
//
// This program is free software; you can redistribute it and/or
// modify it under the terms of the GNU General Public License
// as published by the Free Software Foundation; either version 2
// of the License, or (at your option) any later version.
//
// This program is distributed in the hope that it will be useful,
// but WITHOUT ANY WARRANTY; without even the implied warranty of
// MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
// GNU General Public License for more details.
//
// DESCRIPTION:
//   Profile tab: the signed-in player's career summary (overall + per game
//   type), their match history (paged, newest first) and the scoreboard of the
//   selected match. Reads /api/profile/me* through the SocialController's REST
//   worker; parsing happens here on the UI thread. XRC-subclassed like the
//   other social tabs.
//
//-----------------------------------------------------------------------------

#pragma once

#include <wx/panel.h>

#include <string>
#include <vector>

#include "social_controller.h"

class wxAdvancedListCtrl;
class wxButton;
class wxCommandEvent;
class wxListEvent;
class wxStaticText;

class ProfileTab : public wxPanel
{
	wxDECLARE_DYNAMIC_CLASS(ProfileTab);

  public:
	// Default-constructed by XRC (subclass="ProfileTab"); dlgMain calls PostInit().
	ProfileTab();

	// Retrieve the XRC-built child controls and bind events. Call once.
	void PostInit();

	// Set/clear the active controller on sign-in/out. Clearing wipes the tab
	// back to its signed-out state; after setting one, call Reload() once the
	// controller has been started.
	void SetController(SocialController* controller);

	// Re-fetch the summary and the first page of history (e.g. after a game
	// exits, so the match just played shows up). No-op while signed out.
	void Reload();

  private:
	void OnRefresh(wxCommandEvent& event);
	void OnLoadMore(wxCommandEvent& event);
	void OnMatchSelected(wxListEvent& event);

	void ClearAll(const wxString& status);
	void ApplyProfile(const SocialController::RestResult& r);
	// `append` adds a further page; otherwise the list is replaced.
	void ApplyMatches(const SocialController::RestResult& r, bool append);
	void ApplyScoreboard(const SocialController::RestResult& r);
	void UpdateMoreButton();

	SocialController* m_controller = nullptr;

	wxStaticText* m_name = nullptr;
	wxStaticText* m_info = nullptr;
	wxStaticText* m_historyCount = nullptr;
	wxStaticText* m_scoreHeader = nullptr;
	wxButton* m_refresh = nullptr;
	wxButton* m_more = nullptr;
	wxAdvancedListCtrl* m_summary = nullptr;
	wxAdvancedListCtrl* m_matches = nullptr;
	wxAdvancedListCtrl* m_scoreboard = nullptr;

	// Row-order match ids for the history list (not sortable, so a row index
	// maps straight to an id here).
	std::vector<long long> m_matchIds;
	int m_loadedPage = 0;
	int m_totalMatches = 0;
	bool m_loading = false;

	// Bumped on every sign-in/out and reload so a late response from an older
	// request (or an older session) is dropped instead of rendered.
	unsigned m_generation = 0;
	long long m_selectedMatch = -1;
};
