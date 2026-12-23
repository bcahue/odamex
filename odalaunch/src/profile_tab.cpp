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
//   Profile tab. See profile_tab.h.
//
//-----------------------------------------------------------------------------

#include "profile_tab.h"

#include <wx/button.h>
#include <wx/datetime.h>
#include <wx/listctrl.h>
#include <wx/numformatter.h>
#include <wx/stattext.h>
#include <wx/xrc/xmlres.h>

#include <json/json.h>

#include <cstdlib>
#include <memory>

#include "lst_custom.h"

wxIMPLEMENT_DYNAMIC_CLASS(ProfileTab, wxPanel);

namespace
{
constexpr int kPageSize = 25;
constexpr int kTicRate = 35;

bool ParseJson(const std::string& body, Json::Value& out)
{
	Json::CharReaderBuilder builder;
	const std::unique_ptr<Json::CharReader> reader(builder.newCharReader());
	std::string errs;
	return reader->parse(body.data(), body.data() + body.size(), &out, &errs);
}

wxString Str(const Json::Value& v, const char* key)
{
	const Json::Value& f = v[key];
	return f.isString() ? wxString::FromUTF8(f.asString()) : wxString();
}

int Int(const Json::Value& v, const char* key)
{
	const Json::Value& f = v[key];
	return f.isNumeric() ? f.asInt() : 0;
}

long long Int64(const Json::Value& v, const char* key)
{
	const Json::Value& f = v[key];
	return f.isNumeric() ? f.asInt64() : 0;
}

double Dbl(const Json::Value& v, const char* key)
{
	const Json::Value& f = v[key];
	return f.isNumeric() ? f.asDouble() : 0.0;
}

wxString Num(long long n)
{
	return wxNumberFormatter::ToString(static_cast<long>(n), wxNumberFormatter::Style_WithThousandsSep);
}

wxString Ratio(double r)
{
	return wxString::Format("%.2f", r);
}

// ISO-8601 DateTimeOffset ("2026-12-22T21:15:03.1234567+00:00" / "...Z") to a
// local "YYYY-MM-DD HH:MM". Empty for null/unparseable input.
wxString LocalStamp(const Json::Value& v, const char* key, bool withTime = true)
{
	const Json::Value& f = v[key];
	if (!f.isString())
		return wxString();
	const std::string iso = f.asString();
	if (iso.size() < 19)
		return wxString();

	wxDateTime dt;
	if (!dt.ParseISOCombined(wxString::FromUTF8(iso.substr(0, 19))))
		return wxString::FromUTF8(iso.substr(0, 10));

	// Normalise to UTC using the trailing offset, if any.
	const size_t tz = iso.find_first_of("+-", 19);
	if (tz != std::string::npos && iso.size() >= tz + 6)
	{
		const int hh = std::atoi(iso.substr(tz + 1, 2).c_str());
		const int mm = std::atoi(iso.substr(tz + 4, 2).c_str());
		const wxTimeSpan off(hh, mm);
		dt = iso[tz] == '+' ? dt - off : dt + off;
	}
	dt = dt.FromTimezone(wxDateTime::UTC);
	return dt.Format(withTime ? "%Y-%m-%d %H:%M" : "%Y-%m-%d");
}

wxString GameTypeName(int gt)
{
	switch (gt)
	{
	case 0: return "Cooperative";
	case 1: return "Deathmatch";
	case 2: return "Team DM";
	case 3: return "CTF";
	case 4: return "Horde";
	default: return wxString::Format("Mode %d", gt);
	}
}

wxString TeamName(int team)
{
	switch (team)
	{
	case 0: return "Blue";
	case 1: return "Red";
	case 2: return "Green";
	default: return wxString();
	}
}

// Server-side MatchOutcome enum (serialised as its integer value).
wxString OutcomeName(int outcome)
{
	switch (outcome)
	{
	case 1: return "Win";
	case 2: return "Loss";
	case 3: return "Draw";
	default: return wxString::FromUTF8("\xE2\x80\x94"); // em dash: not attributable
	}
}

wxString Duration(int tics)
{
	const int secs = tics / kTicRate;
	return wxString::Format("%d:%02d", secs / 60, secs % 60);
}

wxString MapLabel(const Json::Value& v)
{
	const wxString number = Str(v, "mapNumber");
	const wxString name = Str(v, "mapName");
	if (name.empty() || name.CmpNoCase(number) == 0)
		return number;
	return number + "  " + name;
}

wxString ErrorText(const SocialController::RestResult& r, const char* what)
{
	if (r.status == 0)
		return "Couldn't reach the server.";
	if (r.status == 401 || r.status == 403)
		return "Your session has expired. Sign in again to view your profile.";
	return wxString::Format("Couldn't load %s (error %d).", what, r.status);
}

void AddSummaryRow(wxAdvancedListCtrl* list, const wxString& label, const Json::Value& t)
{
	const int matches = Int(t, "matchesPlayed");
	const int wins = Int(t, "wins");
	const long row = list->ALCInsertItem(label);
	list->SetItem(row, 1, Num(matches));
	list->SetItem(row, 2, wxString::Format("%d / %d / %d", wins, Int(t, "losses"), Int(t, "draws")));
	list->SetItem(row, 3, matches > 0 ? wxString::Format("%d%%", wins * 100 / matches) : wxString());
	list->SetItem(row, 4, Num(Int(t, "kills")));
	list->SetItem(row, 5, Num(Int(t, "deaths")));
	list->SetItem(row, 6, Ratio(Dbl(t, "killDeathRatio")));
	list->SetItem(row, 7, Num(Int(t, "captures")));
	list->SetItem(row, 8, Num(Int64(t, "totalDamage")));
}
} // namespace

ProfileTab::ProfileTab() = default;

void ProfileTab::PostInit()
{
	m_name = XRCCTRL(*this, "Id_ProfileName", wxStaticText);
	m_info = XRCCTRL(*this, "Id_ProfileInfo", wxStaticText);
	m_historyCount = XRCCTRL(*this, "Id_ProfileHistoryCount", wxStaticText);
	m_scoreHeader = XRCCTRL(*this, "Id_ProfileScoreHeader", wxStaticText);
	m_refresh = XRCCTRL(*this, "Id_ProfileRefresh", wxButton);
	m_more = XRCCTRL(*this, "Id_ProfileMore", wxButton);
	m_summary = XRCCTRL(*this, "Id_ProfileSummary", wxAdvancedListCtrl);
	m_matches = XRCCTRL(*this, "Id_ProfileMatches", wxAdvancedListCtrl);
	m_scoreboard = XRCCTRL(*this, "Id_ProfileScoreboard", wxAdvancedListCtrl);

	wxFont big = m_name->GetFont();
	big.SetPointSize(big.GetPointSize() + 4);
	big.MakeBold();
	m_name->SetFont(big);

	// None of the lists sort (HeaderUsable(false)) so row indices map straight
	// onto the data captured alongside them.
	m_summary->HeaderUsable(false);
	m_summary->InsertColumn(0, "Mode", wxLIST_FORMAT_LEFT, 110);
	m_summary->InsertColumn(1, "Matches", wxLIST_FORMAT_RIGHT, 64);
	m_summary->InsertColumn(2, "W / L / D", wxLIST_FORMAT_CENTER, 90);
	m_summary->InsertColumn(3, "Win %", wxLIST_FORMAT_RIGHT, 56);
	m_summary->InsertColumn(4, "Kills", wxLIST_FORMAT_RIGHT, 60);
	m_summary->InsertColumn(5, "Deaths", wxLIST_FORMAT_RIGHT, 60);
	m_summary->InsertColumn(6, "K/D", wxLIST_FORMAT_RIGHT, 50);
	m_summary->InsertColumn(7, "Caps", wxLIST_FORMAT_RIGHT, 50);
	m_summary->InsertColumn(8, "Damage", wxLIST_FORMAT_RIGHT, 80);

	m_matches->HeaderUsable(false);
	m_matches->InsertColumn(0, "Date", wxLIST_FORMAT_LEFT, 120);
	m_matches->InsertColumn(1, "Map", wxLIST_FORMAT_LEFT, 150);
	m_matches->InsertColumn(2, "Mode", wxLIST_FORMAT_LEFT, 90);
	m_matches->InsertColumn(3, "Result", wxLIST_FORMAT_LEFT, 56);
	m_matches->InsertColumn(4, "Team", wxLIST_FORMAT_LEFT, 50);
	m_matches->InsertColumn(5, "K", wxLIST_FORMAT_RIGHT, 40);
	m_matches->InsertColumn(6, "D", wxLIST_FORMAT_RIGHT, 40);
	m_matches->InsertColumn(7, "K/D", wxLIST_FORMAT_RIGHT, 50);
	m_matches->InsertColumn(8, "Caps", wxLIST_FORMAT_RIGHT, 44);
	m_matches->InsertColumn(9, "Damage", wxLIST_FORMAT_RIGHT, 64);
	m_matches->InsertColumn(10, "Length", wxLIST_FORMAT_RIGHT, 56);
	m_matches->InsertColumn(11, "Server", wxLIST_FORMAT_LEFT, 180);
	m_matches->Bind(wxEVT_LIST_ITEM_SELECTED, &ProfileTab::OnMatchSelected, this);

	m_scoreboard->HeaderUsable(false);
	m_scoreboard->InsertColumn(0, "Player", wxLIST_FORMAT_LEFT, 160);
	m_scoreboard->InsertColumn(1, "Team", wxLIST_FORMAT_LEFT, 56);
	m_scoreboard->InsertColumn(2, "K", wxLIST_FORMAT_RIGHT, 40);
	m_scoreboard->InsertColumn(3, "D", wxLIST_FORMAT_RIGHT, 40);
	m_scoreboard->InsertColumn(4, "K/D", wxLIST_FORMAT_RIGHT, 50);
	m_scoreboard->InsertColumn(5, "Caps", wxLIST_FORMAT_RIGHT, 44);
	m_scoreboard->InsertColumn(6, "Assists", wxLIST_FORMAT_RIGHT, 56);
	m_scoreboard->InsertColumn(7, "Returns", wxLIST_FORMAT_RIGHT, 56);
	m_scoreboard->InsertColumn(8, "Damage", wxLIST_FORMAT_RIGHT, 64);
	m_scoreboard->InsertColumn(9, "Best spree", wxLIST_FORMAT_RIGHT, 70);

	m_refresh->Bind(wxEVT_BUTTON, &ProfileTab::OnRefresh, this);
	m_more->Bind(wxEVT_BUTTON, &ProfileTab::OnLoadMore, this);

	ClearAll("Sign in to view your profile and match history.");
}

void ProfileTab::SetController(SocialController* controller)
{
	m_controller = controller;
	++m_generation;
	if (!controller)
	{
		ClearAll("Sign in to view your profile and match history.");
		return;
	}
	// The first load is the caller's job (dlgMain calls Reload() once the
	// controller's worker has started; work queued before then is dropped).
	m_refresh->Enable(true);
}

void ProfileTab::Reload()
{
	if (!m_controller)
		return;

	const unsigned gen = ++m_generation;
	m_loading = true;
	m_info->SetLabel("Loading...");
	UpdateMoreButton();

	m_controller->FetchProfile(kPageSize, [this, gen](SocialController::RestResult profile,
	                                                  SocialController::RestResult matches) {
		if (gen != m_generation)
			return;
		m_loading = false;
		ApplyProfile(profile);
		ApplyMatches(matches, false);
	});
}

void ProfileTab::OnRefresh(wxCommandEvent& WXUNUSED(event))
{
	Reload();
}

void ProfileTab::OnLoadMore(wxCommandEvent& WXUNUSED(event))
{
	if (!m_controller || m_loading)
		return;

	const unsigned gen = m_generation;
	m_loading = true;
	UpdateMoreButton();

	m_controller->FetchMyMatches(m_loadedPage + 1, kPageSize,
	                             [this, gen](SocialController::RestResult matches) {
		                             if (gen != m_generation)
			                             return;
		                             m_loading = false;
		                             ApplyMatches(matches, true);
	                             });
}

void ProfileTab::OnMatchSelected(wxListEvent& event)
{
	const long row = event.GetIndex();
	if (!m_controller || row < 0 || row >= static_cast<long>(m_matchIds.size()))
		return;

	const long long id = m_matchIds[row];
	if (id == m_selectedMatch)
		return;
	m_selectedMatch = id;

	m_scoreboard->DeleteAllItems();
	m_scoreHeader->SetLabel("Scoreboard - loading...");

	const unsigned gen = m_generation;
	m_controller->FetchMatchDetail(id, [this, gen, id](SocialController::RestResult match) {
		// Drop it if the session changed or the user has moved on to another row.
		if (gen != m_generation || id != m_selectedMatch)
			return;
		ApplyScoreboard(match);
	});
}

void ProfileTab::ClearAll(const wxString& status)
{
	m_loading = false;
	m_loadedPage = 0;
	m_totalMatches = 0;
	m_selectedMatch = -1;
	m_matchIds.clear();

	m_name->SetLabel("Profile");
	m_info->SetLabel(status);
	m_historyCount->SetLabel(wxString());
	m_scoreHeader->SetLabel("Scoreboard");
	m_summary->DeleteAllItems();
	m_matches->DeleteAllItems();
	m_scoreboard->DeleteAllItems();
	m_refresh->Enable(m_controller != nullptr);
	UpdateMoreButton();
	Layout();
}

void ProfileTab::ApplyProfile(const SocialController::RestResult& r)
{
	m_summary->DeleteAllItems();

	Json::Value root;
	if (!r.ok || !ParseJson(r.body, root) || !root.isObject())
	{
		m_info->SetLabel(r.ok ? wxString("Couldn't read the profile response.")
		                      : ErrorText(r, "your profile"));
		Layout();
		return;
	}

	const wxString name = Str(root, "userName");
	m_name->SetLabel(name.empty() ? wxString("Your profile") : name);

	const Json::Value& totals = root["totals"];
	wxArrayString bits;
	const wxString since = LocalStamp(root, "memberSince", false);
	if (!since.empty())
		bits.Add("Member since " + since);
	const wxString last = LocalStamp(totals, "lastPlayedAt");
	if (!last.empty())
		bits.Add("Last played " + last);
	if (Int(totals, "matchesPlayed") > 0)
	{
		bits.Add(wxString::Format("Best spree %d", Int(totals, "bestSpree")));
		bits.Add(wxString::Format("Best multi-kill %d", Int(totals, "bestMultiKill")));
	}
	else
	{
		bits.Add("No matches recorded yet - play on an authenticated server to start tracking stats.");
	}
	wxString info;
	for (size_t i = 0; i < bits.size(); ++i)
	{
		if (i)
			info += "   |   ";
		info += bits[i];
	}
	m_info->SetLabel(info);

	AddSummaryRow(m_summary, "All modes", totals);
	const Json::Value& byType = root["byGameType"];
	if (byType.isArray())
	{
		for (const Json::Value& g : byType)
			AddSummaryRow(m_summary, GameTypeName(Int(g, "gameType")), g["totals"]);
	}

	// Bold the overall row so it reads as the headline.
	if (m_summary->GetItemCount() > 0)
	{
		wxFont bold = m_summary->GetFont();
		bold.MakeBold();
		m_summary->SetItemFont(0, bold);
	}
	Layout();
}

void ProfileTab::ApplyMatches(const SocialController::RestResult& r, bool append)
{
	if (!append)
	{
		m_matches->DeleteAllItems();
		m_matchIds.clear();
		m_loadedPage = 0;
		m_totalMatches = 0;
		m_selectedMatch = -1;
		m_scoreboard->DeleteAllItems();
		m_scoreHeader->SetLabel("Scoreboard");
	}

	Json::Value root;
	if (!r.ok || !ParseJson(r.body, root) || !root.isObject())
	{
		m_historyCount->SetLabel(r.ok ? wxString("Couldn't read the match history.")
		                              : ErrorText(r, "match history"));
		UpdateMoreButton();
		Layout();
		return;
	}

	m_loadedPage = Int(root, "page");
	m_totalMatches = Int(root, "totalCount");

	const Json::Value& list = root["matches"];
	if (list.isArray())
	{
		for (const Json::Value& m : list)
		{
			const long row = m_matches->ALCInsertItem(LocalStamp(m, "matchEndedAt"));
			m_matches->SetItem(row, 1, MapLabel(m));
			m_matches->SetItem(row, 2, GameTypeName(Int(m, "gameType")));
			m_matches->SetItem(row, 3, OutcomeName(Int(m, "outcome")));
			const Json::Value& st = m["stats"]; // shared PlayerStatLine
			m_matches->SetItem(row, 4, TeamName(Int(st, "team")));
			m_matches->SetItem(row, 5, Num(Int(st, "kills")));
			m_matches->SetItem(row, 6, Num(Int(st, "deaths")));
			m_matches->SetItem(row, 7, Ratio(Dbl(st, "killDeathRatio")));
			m_matches->SetItem(row, 8, Num(Int(st, "captures")));
			m_matches->SetItem(row, 9, Num(Int(st, "totalDamage")));
			m_matches->SetItem(row, 10, Duration(Int(m, "durationTics")));
			m_matches->SetItem(row, 11, Str(m, "hostName"));
			m_matchIds.push_back(Int64(m, "matchId"));
		}
	}

	if (m_totalMatches == 0)
		m_historyCount->SetLabel("No matches yet.");
	else
		m_historyCount->SetLabel(wxString::Format("Showing %zu of %d", m_matchIds.size(),
		                                          m_totalMatches));
	UpdateMoreButton();
	Layout();
}

void ProfileTab::ApplyScoreboard(const SocialController::RestResult& r)
{
	m_scoreboard->DeleteAllItems();

	Json::Value root;
	if (!r.ok || !ParseJson(r.body, root) || !root["match"].isObject())
	{
		m_scoreHeader->SetLabel(r.status == 404 ? wxString("Scoreboard - match not found")
		                                        : "Scoreboard - " + ErrorText(r, "the scoreboard"));
		return;
	}

	const Json::Value& m = root["match"];
	m_scoreHeader->SetLabel(wxString::Format("Scoreboard - %s, %s (%s)", MapLabel(m),
	                                         GameTypeName(Int(m, "gameType")),
	                                         OutcomeName(Int(m, "outcome"))));

	wxFont bold = m_scoreboard->GetFont();
	bold.MakeBold();

	const Json::Value& players = m["players"];
	if (!players.isArray())
		return;
	for (const Json::Value& p : players)
	{
		const bool self = p["isSelf"].isBool() && p["isSelf"].asBool();
		const Json::Value& st = p["stats"]; // shared PlayerStatLine
		const long row = m_scoreboard->ALCInsertItem(Str(p, "name"));
		m_scoreboard->SetItem(row, 1, TeamName(Int(st, "team")));
		m_scoreboard->SetItem(row, 2, Num(Int(st, "kills")));
		m_scoreboard->SetItem(row, 3, Num(Int(st, "deaths")));
		m_scoreboard->SetItem(row, 4, Ratio(Dbl(st, "killDeathRatio")));
		m_scoreboard->SetItem(row, 5, Num(Int(st, "captures")));
		m_scoreboard->SetItem(row, 6, Num(Int(st, "assists")));
		m_scoreboard->SetItem(row, 7, Num(Int(st, "flagReturns")));
		m_scoreboard->SetItem(row, 8, Num(Int(st, "totalDamage")));
		m_scoreboard->SetItem(row, 9, Num(Int(st, "longestSpree")));
		if (self)
			m_scoreboard->SetItemFont(row, bold);
	}
}

void ProfileTab::UpdateMoreButton()
{
	m_more->Enable(m_controller && !m_loading &&
	               static_cast<int>(m_matchIds.size()) < m_totalMatches);
}
