/*
**	Command & Conquer Generals Zero Hour(tm)
**	Copyright 2025 Electronic Arts Inc.
**
**	This program is free software: you can redistribute it and/or modify
**	it under the terms of the GNU General Public License as published by
**	the Free Software Foundation, either version 3 of the License, or
**	(at your option) any later version.
**
**	This program is distributed in the hope that it will be useful,
**	but WITHOUT ANY WARRANTY; without even the implied warranty of
**	MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
**	GNU General Public License for more details.
**
**	You should have received a copy of the GNU General Public License
**	along with this program.  If not, see <http://www.gnu.org/licenses/>.
*/

// FILE: CampaignHubMenu.cpp //////////////////////////////////////////////////
// Campaign hub: one screen that lists every campaign mission (original Generals campaigns first,
// then Zero Hour), remembers per profile which missions were beaten and on which difficulty,
// and starts any unlocked mission on any difficulty.
//
// Data:
//   Window\Menus\CampaignHub.wnd                 the screen (optional; without it the main menu keeps the vanilla flow)
//   Data\INI\Campaign\*.ini                      extra campaigns, e.g. GEN_USA / GEN_CHINA / GEN_GLA
//   HUB:<campaign>_<mission>                     optional mission title label
//   HUB:<campaign>_<mission>_Desc                optional briefing line
//   CampaignProgress.ini (user data folder)      <campaign>.<mission> = best difficulty (0 easy, 1 normal, 2 hard)
//                                                <campaign>.<mission>.time<difficulty> = best in-game time, logic frames
//                                                UnlockAll = yes unlocks every mission
///////////////////////////////////////////////////////////////////////////////

#include "PreRTS.h"	// This must go first in EVERY cpp file in the GameEngine

#include "Common/GameEngine.h"
#include "Common/GlobalData.h"
#include "Common/MessageStream.h"
#include "Common/NameKeyGenerator.h"
#include "Common/OptionPreferences.h"
#include "Common/RandomValue.h"
#include "Common/SkirmishBattleHonors.h"
#include "Common/UserPreferences.h"
#include "Common/FileSystem.h"
#include "GameClient/CampaignManager.h"
#include "GameClient/CampaignProgress.h"
#include "GameClient/ChallengeGenerals.h"
#include "GameClient/GameText.h"
#include "GameClient/GameWindowManager.h"
#include "GameClient/GameWindowTransitions.h"
#include "GameClient/Gadget.h"
#include "GameClient/GadgetListBox.h"
#include "GameClient/GadgetPushButton.h"
#include "GameClient/GadgetRadioButton.h"
#include "GameClient/GadgetStaticText.h"
#include "GameClient/Image.h"
#include "GameClient/KeyDefs.h"
#include "GameClient/Shell.h"
#include "GameClient/WindowLayout.h"
#include "GameLogic/GameLogic.h"
#include "GameLogic/ScriptEngine.h"

//-------------------------------------------------------------------------------------------------
// Progress store
//-------------------------------------------------------------------------------------------------
class CampaignProgressPrefs : public UserPreferences
{
public:
	CampaignProgressPrefs() { load("CampaignProgress.ini"); }
	virtual ~CampaignProgressPrefs() override {}
};

static AsciiString progressKey( const AsciiString& campaign, const AsciiString& mission )
{
	AsciiString key;
	key.format("%s.%s", campaign.str(), mission.str());
	key.toLower();
	return key;
}

Int campaignProgressGetBest( const AsciiString& campaign, const AsciiString& mission )
{
	CampaignProgressPrefs prefs;
	Int best = prefs.getInt(progressKey(campaign, mission), CAMPAIGN_PROGRESS_NONE);
	if (best < DIFFICULTY_EASY || best > DIFFICULTY_HARD)
		return CAMPAIGN_PROGRESS_NONE;
	return best;
}

static AsciiString timeKey( const AsciiString& campaign, const AsciiString& mission, Int difficulty )
{
	AsciiString key;
	key.format("%s.time%d", progressKey(campaign, mission).str(), difficulty);
	return key;
}

// in-game time as h:mm:ss or m:ss
static UnicodeString formatGameTime( Int frames )
{
	const Int seconds = frames / LOGICFRAMES_PER_SECOND;
	UnicodeString text;
	if (seconds >= 3600)
		text.format(L"%d:%02d:%02d", seconds / 3600, (seconds / 60) % 60, seconds % 60);
	else
		text.format(L"%d:%02d", seconds / 60, seconds % 60);
	return text;
}

static UnicodeString s_pendingRecordLine;
static Int s_victoryFrame = 0;

void campaignProgressNoteVictoryFrame( Int frame )
{
	s_victoryFrame = frame;
}

Int campaignProgressTakeVictoryFrame()
{
	const Int frame = s_victoryFrame;
	s_victoryFrame = 0;
	return frame;
}

Int campaignProgressGetBestTime( const AsciiString& campaign, const AsciiString& mission, Int difficulty )
{
	CampaignProgressPrefs prefs;
	const Int frames = prefs.getInt(timeKey(campaign, mission, difficulty), 0);
	return frames > 0 ? frames : 0;
}

void campaignProgressRecordVictory( const AsciiString& campaign, const AsciiString& mission, Int difficulty, Int frames )
{
	s_pendingRecordLine.clear();
	if (campaign.isEmpty() || mission.isEmpty())
		return;
	if (difficulty < DIFFICULTY_EASY || difficulty > DIFFICULTY_HARD)
		return;
	CampaignProgressPrefs prefs;
	const AsciiString key = progressKey(campaign, mission);
	Bool changed = FALSE;
	Int best = prefs.getInt(key, CAMPAIGN_PROGRESS_NONE);
	if (difficulty > best)
	{
		prefs.setInt(key, difficulty);
		changed = TRUE;
	}

	if (frames > 0)
	{
		const AsciiString tkey = timeKey(campaign, mission, difficulty);
		const Int previous = prefs.getInt(tkey, 0);
		const UnicodeString now = formatGameTime(frames);
		if (previous <= 0)
		{
			s_pendingRecordLine.format(TheGameText->FETCH_OR_SUBSTITUTE("HUB:TimeFirst", L"Mission time: %s").str(), now.str());
			prefs.setInt(tkey, frames);
			changed = TRUE;
		}
		else if (frames < previous)
		{
			s_pendingRecordLine.format(TheGameText->FETCH_OR_SUBSTITUTE("HUB:TimeRecord", L"New record: %s (previous best %s)").str(),
				now.str(), formatGameTime(previous).str());
			prefs.setInt(tkey, frames);
			changed = TRUE;
		}
		else
		{
			s_pendingRecordLine.format(TheGameText->FETCH_OR_SUBSTITUTE("HUB:TimeNoRecord", L"Mission time: %s (record %s)").str(),
				now.str(), formatGameTime(previous).str());
		}
	}

	if (changed)
		prefs.write();
}

void campaignProgressShowRecord( GameWindow *scoreScreenParent )
{
	GameWindow *text = TheWindowManager->winGetWindowFromId( scoreScreenParent,
		TheNameKeyGenerator->nameToKey("ScoreScreen.wnd:ZH2RecordText") );
	if (text == nullptr)
		return;
	if (s_pendingRecordLine.isEmpty())
	{
		text->winHide(TRUE);
		return;
	}
	GadgetStaticTextSetText(text, s_pendingRecordLine);
	text->winHide(FALSE);
	s_pendingRecordLine.clear();
}

Bool campaignHubIsAvailable()
{
	return TheFileSystem && TheFileSystem->doesFileExist("Window\\Menus\\CampaignHub.wnd");
}

static AsciiString s_initialCampaign;

void campaignHubSetInitialCampaign( const AsciiString& campaign )
{
	s_initialCampaign = campaign;
}

//-------------------------------------------------------------------------------------------------
// Main menu: one Campaigns button instead of USA / GLA / China
//-------------------------------------------------------------------------------------------------
static GameWindow *findMainMenuWindow( GameWindow *parent, const char *name )
{
	return TheWindowManager->winGetWindowFromId(parent, TheNameKeyGenerator->nameToKey(name));
}

// Removed for good: the window transitions show their windows again and expect to find them, so the
// window stays but is parked far off screen, where it can't be seen or clicked.
enum { MAIN_MENU_PARKED_POS = -20000 };

static void removeMainMenuWindow( GameWindow *parent, const char *name )
{
	GameWindow *win = findMainMenuWindow(parent, name);
	if (!win)
		return;
	win->winHide(TRUE);
	win->winSetPosition(MAIN_MENU_PARKED_POS, MAIN_MENU_PARKED_POS);
}

void campaignHubSetupMainMenu( GameWindow *parent )
{
	if (!parent || !campaignHubIsAvailable())
		return;
	GameWindow *usa = findMainMenuWindow(parent, "MainMenu.wnd:ButtonUSA");
	GameWindow *gla = findMainMenuWindow(parent, "MainMenu.wnd:ButtonGLA");
	GameWindow *china = findMainMenuWindow(parent, "MainMenu.wnd:ButtonChina");
	if (!usa || !gla || !china)
		return;

	Int x, usaY, glaY, chinaY;
	usa->winGetPosition(&x, &usaY);
	china->winGetPosition(&x, &chinaY);
	gla->winGetPosition(&x, &glaY);
	if (x == MAIN_MENU_PARKED_POS)
		return;	// already set up
	const Int rowsRemoved = 2 * (glaY - usaY);

	GadgetButtonSetText(usa, TheGameText->FETCH_OR_SUBSTITUTE("HUB:MenuButton", L"CAMPAIGNS"));
	usa->winSetTooltip(TheGameText->FETCH_OR_SUBSTITUTE("HUB:MenuButtonTip", L"Every campaign mission, on any difficulty"));

	// The three faction medallions under the menu stay: together they are the campaign's emblem.
	// WindowTransitions.ini (ZH2 data) makes hovering Campaigns grow all three.
	removeMainMenuWindow(parent, "MainMenu.wnd:ButtonGLA");
	removeMainMenuWindow(parent, "MainMenu.wnd:ButtonChina");

	// close the gap the two buttons leave: every button below them in the panel moves up, including
	// ones a mod adds (NProject's Custom Mission stayed behind, under Back and outside the frame)
	Int usaW, usaH;
	usa->winGetSize(&usaW, &usaH);
	for (GameWindow *sib = usa->winGetParent() ? usa->winGetParent()->winGetChild() : nullptr; sib; sib = sib->winGetNext())
	{
		Int sx, sy;
		sib->winGetPosition(&sx, &sy);
		if ((sib->winGetStyle() & GWS_PUSH_BUTTON) && sy > chinaY && abs(sx - x) <= usaW / 4)
			sib->winSetPosition(sx, sy - rowsRemoved);
	}
	GameWindow *border = findMainMenuWindow(parent, "MainMenu.wnd:MapBorder");
	if (border)
	{
		Int w, h;
		border->winGetSize(&w, &h);
		border->winSetSize(w, h - rowsRemoved);
	}
}

//-------------------------------------------------------------------------------------------------
// Screen state
//-------------------------------------------------------------------------------------------------
enum { HUB_NUM_TABS = 6, HUB_MAX_MISSIONS = 32, HUB_NUM_DIFFICULTIES = 3, HUB_NUM_SPEEDS = CHALLENGE_SPEED_PRESET_COUNT };

// Original Generals campaigns first, then Zero Hour (Campaign.ini names), each game in its story order:
// Generals China -> GLA -> USA, Zero Hour USA -> GLA -> China. Missing campaigns are hidden.
// The tab buttons in CampaignHub.wnd use the same order.
static const char *const s_tabCampaignNames[HUB_NUM_TABS] = { "GEN_CHINA", "GEN_GLA", "GEN_USA", "USA", "GLA", "China" };

static Campaign *s_tabCampaign[HUB_NUM_TABS];
static Int s_currentTab = -1;

static Mission *s_missions[HUB_MAX_MISSIONS];
static Int s_missionBest[HUB_MAX_MISSIONS];
static Bool s_missionUnlocked[HUB_MAX_MISSIONS];
static Int s_missionCount = 0;
static Int s_selectedMission = -1;
static Int s_difficulty = DIFFICULTY_NORMAL;

static GameWindow *parentMenu = nullptr;
// fade in/out like the challenge menu: the controls live in GadgetParent, hidden until the fade shows them
static const char *const HUB_FADE_GROUP = "CampaignHubFade";
static Int s_fadeDelay = 0;
static Bool s_isShuttingDown = FALSE;
static GameWindow *buttonPlay = nullptr;
static GameWindow *buttonBack = nullptr;
static GameWindow *listMissions = nullptr;
static GameWindow *listBriefing = nullptr;
static GameWindow *textMissionTitle = nullptr;
static GameWindow *textBest = nullptr;
static GameWindow *textProgress = nullptr;
static GameWindow *buttonTab[HUB_NUM_TABS];
static GameWindow *buttonDifficulty[HUB_NUM_DIFFICULTIES];
static GameWindow *buttonSpeed[HUB_NUM_SPEEDS];

static NameKeyType buttonPlayID = NAMEKEY_INVALID;
static NameKeyType buttonBackID = NAMEKEY_INVALID;
static NameKeyType listMissionsID = NAMEKEY_INVALID;
static NameKeyType buttonTabID[HUB_NUM_TABS];
static NameKeyType buttonDifficultyID[HUB_NUM_DIFFICULTIES];
static NameKeyType buttonSpeedID[HUB_NUM_SPEEDS];

static const Color COLOR_TOGGLE_ON = GameMakeColor(186, 255, 12, 255);
static const Color COLOR_TOGGLE_OFF = GameMakeColor(255, 255, 255, 255);
static const Color COLOR_TOGGLE_BORDER = GameMakeColor(0, 0, 0, 255);
static const Color COLOR_UNLOCKED = GameMakeColor(255, 255, 255, 255);
static const Color COLOR_BEATEN = GameMakeColor(186, 255, 12, 255);
static const Color COLOR_LOCKED = GameMakeColor(110, 110, 120, 255);
static const Color COLOR_INFO = GameMakeColor(230, 230, 230, 255);

static GameWindow *findChild( const char *name, NameKeyType *idOut = nullptr )
{
	AsciiString full;
	full.format("CampaignHub.wnd:%s", name);
	NameKeyType id = TheNameKeyGenerator->nameToKey(full);
	if (idOut)
		*idOut = id;
	return TheWindowManager->winGetWindowFromId(parentMenu, id);
}

static UnicodeString difficultyName( Int difficulty )
{
	switch (difficulty)
	{
		case DIFFICULTY_EASY: return TheGameText->fetch("GUI:Easy");
		case DIFFICULTY_HARD: return TheGameText->fetch("GUI:Hard");
		default: return TheGameText->fetch("GUI:Medium");
	}
}

static UnicodeString missionTitle( Campaign *campaign, Mission *mission, Int index )
{
	AsciiString label;
	label.format("HUB:%s_%s", campaign->m_name.str(), mission->m_name.str());
	Bool exists = FALSE;
	UnicodeString text = TheGameText->fetch(label, &exists);
	if (exists && !text.isEmpty())
		return text;
	if (mission->m_locationNameLabel.isNotEmpty())
	{
		text = TheGameText->fetch(mission->m_locationNameLabel, &exists);
		if (exists && !text.isEmpty())
			return text;
	}
	UnicodeString fallback;
	fallback.format(TheGameText->FETCH_OR_SUBSTITUTE("HUB:MissionN", L"Mission %d").str(), index + 1);
	return fallback;
}

// Campaigns of the vanilla game that were finished before the hub existed unlock all their missions.
static Bool vanillaCampaignComplete( Campaign *campaign )
{
	SkirmishBattleHonors stats;
	for (Int d = DIFFICULTY_EASY; d <= DIFFICULTY_HARD; ++d)
	{
		if (campaign->m_name.compareNoCase("USA") == 0 && stats.getUSACampaignComplete((GameDifficulty)d))
			return TRUE;
		if (campaign->m_name.compareNoCase("China") == 0 && stats.getCHINACampaignComplete((GameDifficulty)d))
			return TRUE;
		if (campaign->m_name.compareNoCase("GLA") == 0 && stats.getGLACampaignComplete((GameDifficulty)d))
			return TRUE;
	}
	return FALSE;
}

static void collectMissions( Campaign *campaign )
{
	s_missionCount = 0;
	if (!campaign)
		return;

	CampaignProgressPrefs prefs;
	const Bool unlockAll = prefs.getBool("UnlockAll", FALSE) || vanillaCampaignComplete(campaign);

	Mission *mission = campaign->getNextMission(nullptr);
	Bool previousBeaten = TRUE;
	while (mission && s_missionCount < HUB_MAX_MISSIONS)
	{
		// guard against NextMission loops
		Bool seen = FALSE;
		for (Int k = 0; k < s_missionCount; ++k)
		{
			if (s_missions[k] == mission)
				seen = TRUE;
		}
		if (seen)
			break;

		Int best = prefs.getInt(progressKey(campaign->m_name, mission->m_name), CAMPAIGN_PROGRESS_NONE);
		if (best < DIFFICULTY_EASY || best > DIFFICULTY_HARD)
			best = CAMPAIGN_PROGRESS_NONE;

		s_missions[s_missionCount] = mission;
		s_missionBest[s_missionCount] = best;
		s_missionUnlocked[s_missionCount] = unlockAll || previousBeaten || best != CAMPAIGN_PROGRESS_NONE;
		previousBeaten = (best != CAMPAIGN_PROGRESS_NONE);
		++s_missionCount;

		mission = campaign->getNextMission(mission);
	}
}

// Tabs, difficulty and speed are push buttons that stay lit while chosen. The button template has no
// "selected" images, and a check-like button without them draws nothing, so use its hilite images.
static void setupToggle( GameWindow *button )
{
	if (!button)
		return;
	GadgetButtonEnableCheckLike(button, TRUE, FALSE);
	GadgetButtonSetLeftEnabledSelectedImage(button, GadgetButtonGetLeftHiliteImage(button));
	GadgetButtonSetMiddleEnabledSelectedImage(button, GadgetButtonGetMiddleHiliteImage(button));
	GadgetButtonSetRightEnabledSelectedImage(button, GadgetButtonGetRightHiliteImage(button));
}

static void markToggle( GameWindow *button, Bool on )
{
	if (!button)
		return;
	GadgetCheckLikeButtonSetVisualCheck(button, on);
	button->winSetEnabledTextColors(on ? COLOR_TOGGLE_ON : COLOR_TOGGLE_OFF, COLOR_TOGGLE_BORDER);
}

static void updateDifficultyButtons()
{
	for (Int d = 0; d < HUB_NUM_DIFFICULTIES; ++d)
		markToggle(buttonDifficulty[d], DIFFICULTY_EASY + d == s_difficulty);
}

static void updateSpeedButtons()
{
	const Int fps = getCampaignGameSpeedFps();
	for (Int i = 0; i < HUB_NUM_SPEEDS; ++i)
		markToggle(buttonSpeed[i], ChallengeSpeedPresetFps[i] == fps);
}

static void updateBestLine();

static void updateMissionDetails()
{
	Campaign *campaign = (s_currentTab >= 0) ? s_tabCampaign[s_currentTab] : nullptr;
	const Bool valid = campaign && s_selectedMission >= 0 && s_selectedMission < s_missionCount;

	if (listBriefing)
		GadgetListBoxReset(listBriefing);

	if (!valid)
	{
		if (textMissionTitle)
			GadgetStaticTextSetText(textMissionTitle, UnicodeString::TheEmptyString);
		if (textBest)
			GadgetStaticTextSetText(textBest, UnicodeString::TheEmptyString);
		if (buttonPlay)
			buttonPlay->winEnable(FALSE);
		return;
	}

	Mission *mission = s_missions[s_selectedMission];

	UnicodeString title;
	title.format(L"%d. %s", s_selectedMission + 1, missionTitle(campaign, mission, s_selectedMission).str());
	if (textMissionTitle)
		GadgetStaticTextSetText(textMissionTitle, title);

	// a locked mission keeps its briefing secret: the story unfolds one mission at a time
	if (listBriefing && !s_missionUnlocked[s_selectedMission])
	{
		UnicodeString rest = TheGameText->FETCH_OR_SUBSTITUTE("HUB:BriefingLocked", L"Classified.\nComplete the previous mission to receive the briefing.");
		UnicodeString row;
		while (rest.nextToken(&row, L"\n"))
			GadgetListBoxAddEntryText(listBriefing, row, COLOR_LOCKED, -1, 0);
	}
	else if (listBriefing)
	{
		Bool exists = FALSE;
		UnicodeString line;
		AsciiString label;

		// location, when the title came from a HUB label
		if (mission->m_locationNameLabel.isNotEmpty())
		{
			label.format("HUB:%s_%s", campaign->m_name.str(), mission->m_name.str());
			TheGameText->fetch(label, &exists);
			if (exists)
			{
				line = TheGameText->fetch(mission->m_locationNameLabel, &exists);
				if (exists && !line.isEmpty())
					GadgetListBoxAddEntryText(listBriefing, line, COLOR_INFO, -1, 0);
			}
		}

		label.format("HUB:%s_%s_Desc", campaign->m_name.str(), mission->m_name.str());
		line = TheGameText->fetch(label, &exists);
		if (exists && !line.isEmpty())
			GadgetListBoxAddEntryText(listBriefing, line, COLOR_INFO, -1, 0);

		// briefing for missions without objective lines in Campaign.ini (Zero Hour), one row per line
		label.format("HUB:%s_%s_Brief", campaign->m_name.str(), mission->m_name.str());
		line = TheGameText->fetch(label, &exists);
		if (exists && !line.isEmpty())
		{
			UnicodeString rest = line;
			UnicodeString row;
			while (rest.nextToken(&row, L"\n"))
				GadgetListBoxAddEntryText(listBriefing, row, COLOR_INFO, -1, 0);
		}

		for (Int i = 0; i < MAX_OBJECTIVE_LINES; ++i)
		{
			if (mission->m_missionObjectivesLabel[i].isEmpty())
				continue;
			line = TheGameText->fetch(mission->m_missionObjectivesLabel[i], &exists);
			if (exists && !line.isEmpty())
				GadgetListBoxAddEntryText(listBriefing, line, COLOR_INFO, -1, 0);
		}
	}

	updateBestLine();

	if (buttonPlay)
		buttonPlay->winEnable(s_missionUnlocked[s_selectedMission]);
}

// "Beaten on: Hard   Best time on Normal: 15:02" (the time for the difficulty chosen below)
static void updateBestLine()
{
	Campaign *campaign = (s_currentTab >= 0) ? s_tabCampaign[s_currentTab] : nullptr;
	if (!campaign || s_selectedMission < 0 || s_selectedMission >= s_missionCount || !textBest)
		return;
	UnicodeString best;
	if (!s_missionUnlocked[s_selectedMission])
		best = TheGameText->FETCH_OR_SUBSTITUTE("HUB:Locked", L"Locked: beat the previous mission first");
	else if (s_missionBest[s_selectedMission] == CAMPAIGN_PROGRESS_NONE)
		best = TheGameText->FETCH_OR_SUBSTITUTE("HUB:NotBeaten", L"Not beaten yet");
	else
		best.format(TheGameText->FETCH_OR_SUBSTITUTE("HUB:BestResult", L"Beaten on: %s").str(), difficultyName(s_missionBest[s_selectedMission]).str());

	const Mission *mission = s_missions[s_selectedMission];
	const Int frames = mission ? campaignProgressGetBestTime(campaign->m_name, mission->m_name, s_difficulty) : 0;
	if (frames > 0)
	{
		UnicodeString time;
		time.format(TheGameText->FETCH_OR_SUBSTITUTE("HUB:BestTime", L"Best time on %s: %s").str(),
			difficultyName(s_difficulty).str(), formatGameTime(frames).str());
		best.concat(L"     ");
		best.concat(time);
	}
	GadgetStaticTextSetText(textBest, best);
}

static void fillMissionList()
{
	if (!listMissions)
		return;
	GadgetListBoxReset(listMissions);

	Campaign *campaign = (s_currentTab >= 0) ? s_tabCampaign[s_currentTab] : nullptr;
	Int beaten = 0;
	Int beatenHard = 0;

	for (Int i = 0; i < s_missionCount; ++i)
	{
		Color color = COLOR_UNLOCKED;
		if (!s_missionUnlocked[i])
			color = COLOR_LOCKED;
		else if (s_missionBest[i] != CAMPAIGN_PROGRESS_NONE)
			color = COLOR_BEATEN;

		UnicodeString name;
		name.format(L"%d. %s", i + 1, missionTitle(campaign, s_missions[i], i).str());

		Int row = GadgetListBoxAddEntryText(listMissions, UnicodeString::TheEmptyString, color, -1, 0);
		if (s_missionBest[i] != CAMPAIGN_PROGRESS_NONE)
		{
			AsciiString imageName;
			imageName.format("SSChevron%dS", s_missionBest[i] - DIFFICULTY_EASY + 1);
			const Image *image = TheMappedImageCollection ? TheMappedImageCollection->findImageByName(imageName) : nullptr;
			if (image)
				GadgetListBoxAddEntryImage(listMissions, image, row, 0, TRUE);
			++beaten;
			if (s_missionBest[i] == DIFFICULTY_HARD)
				++beatenHard;
		}
		GadgetListBoxAddEntryText(listMissions, name, color, row, 1);
	}

	if (textProgress)
	{
		UnicodeString progress;
		progress.format(TheGameText->FETCH_OR_SUBSTITUTE("HUB:Progress", L"Beaten: %d/%d    On Hard: %d/%d").str(),
			beaten, s_missionCount, beatenHard, s_missionCount);
		GadgetStaticTextSetText(textProgress, progress);
	}
}

static void selectMission( Int index )
{
	if (index < 0 || index >= s_missionCount)
		index = (s_missionCount > 0) ? 0 : -1;
	s_selectedMission = index;
	if (listMissions && index >= 0)
		GadgetListBoxSetSelected(listMissions, index);
	updateMissionDetails();
}

static void selectTab( Int tab )
{
	if (tab < 0 || tab >= HUB_NUM_TABS || s_tabCampaign[tab] == nullptr)
		return;
	s_currentTab = tab;

	for (Int t = 0; t < HUB_NUM_TABS; ++t)
		markToggle(buttonTab[t], t == tab);

	collectMissions(s_tabCampaign[tab]);
	fillMissionList();

	// select the first unlocked mission that is not beaten yet, else the last unlocked one
	Int pick = -1;
	for (Int i = 0; i < s_missionCount; ++i)
	{
		if (s_missionUnlocked[i] && s_missionBest[i] == CAMPAIGN_PROGRESS_NONE)
		{
			pick = i;
			break;
		}
		if (s_missionUnlocked[i])
			pick = i;
	}
	selectMission(pick);

	CampaignProgressPrefs prefs;
	prefs.setAsciiString("LastCampaign", s_tabCampaignNames[tab]);
	prefs.write();
}

static void startSelectedMission()
{
	Campaign *campaign = (s_currentTab >= 0) ? s_tabCampaign[s_currentTab] : nullptr;
	if (!campaign || s_selectedMission < 0 || s_selectedMission >= s_missionCount)
		return;
	if (!s_missionUnlocked[s_selectedMission])
		return;

	Mission *mission = s_missions[s_selectedMission];
	TheCampaignManager->setCampaignAndMission(campaign->m_name, mission->m_name);
	if (TheCampaignManager->getCurrentMission() != mission)
		return;

	const GameDifficulty diff = (GameDifficulty)s_difficulty;
	OptionPreferences pref;
	pref.setCampaignDifficulty(diff);
	pref.write();
	TheCampaignManager->setGameDifficulty(diff);
	TheScriptEngine->setGlobalDifficulty(diff);

	TheWritableGlobalData->m_pendingFile = TheCampaignManager->getCurrentMap();

	if (TheGameLogic->isInGame())
		TheGameLogic->clearGameData();

	GameMessage *msg = TheMessageStream->appendMessage( GameMessage::MSG_NEW_GAME );
	msg->appendIntegerArgument(GAME_SINGLE_PLAYER);
	msg->appendIntegerArgument(diff);
	msg->appendIntegerArgument(TheCampaignManager->getRankPoints());
	InitRandom(0);
}

//-------------------------------------------------------------------------------------------------
// Layout callbacks
//-------------------------------------------------------------------------------------------------
void CampaignHubMenuInit( WindowLayout *layout, void *userData )
{
	TheShell->showShellMap(TRUE);

	parentMenu = TheWindowManager->winGetWindowFromId( nullptr, TheNameKeyGenerator->nameToKey( "CampaignHub.wnd:ParentCampaignHub" ) );
	buttonPlay = findChild("ButtonPlay", &buttonPlayID);
	buttonBack = findChild("ButtonBack", &buttonBackID);
	listMissions = findChild("ListMissions", &listMissionsID);
	listBriefing = findChild("ListBriefing");
	textMissionTitle = findChild("TextMissionTitle");
	textBest = findChild("TextBest");
	textProgress = findChild("TextProgress");

	Int initialTab = -1;
	CampaignProgressPrefs prefs;
	AsciiString last = prefs.getAsciiString("LastCampaign", AsciiString::TheEmptyString);

	Int t;
	for (t = 0; t < HUB_NUM_TABS; ++t)
	{
		AsciiString name;
		name.format("ButtonTab%d", t);
		buttonTab[t] = findChild(name.str(), &buttonTabID[t]);
		s_tabCampaign[t] = TheCampaignManager->findCampaign(s_tabCampaignNames[t]);
		if (buttonTab[t])
		{
			setupToggle(buttonTab[t]);
			buttonTab[t]->winHide(s_tabCampaign[t] == nullptr);
		}
		if (s_tabCampaign[t] && s_initialCampaign.isNotEmpty() && s_initialCampaign.compareNoCase(s_tabCampaignNames[t]) == 0)
			initialTab = t;
		if (s_tabCampaign[t] && initialTab < 0 && last.isNotEmpty() && last.compareNoCase(s_tabCampaignNames[t]) == 0)
			initialTab = t;
	}
	// the Generals group label only makes sense when the Generals campaigns are installed
	GameWindow *groupGenerals = findChild("TextGroupGenerals");
	if (groupGenerals)
		groupGenerals->winHide(s_tabCampaign[0] == nullptr && s_tabCampaign[1] == nullptr && s_tabCampaign[2] == nullptr);

	static const char *const difficultyNames[HUB_NUM_DIFFICULTIES] = { "ButtonEasy", "ButtonNormal", "ButtonHard" };
	for (Int d = 0; d < HUB_NUM_DIFFICULTIES; ++d)
	{
		buttonDifficulty[d] = findChild(difficultyNames[d], &buttonDifficultyID[d]);
		setupToggle(buttonDifficulty[d]);
	}

	// game speed presets, the same as in the challenge menu: 1.0x 1.2x 1.5x 2.0x
	for (Int i = 0; i < HUB_NUM_SPEEDS; ++i)
	{
		AsciiString name;
		name.format("ButtonSpeed%d", i);
		buttonSpeed[i] = findChild(name.str(), &buttonSpeedID[i]);
		if (!buttonSpeed[i])
			continue;
		setupToggle(buttonSpeed[i]);
		const Int tenths = (ChallengeSpeedPresetFps[i] * 10 + LOGICFRAMES_PER_SECOND / 2) / LOGICFRAMES_PER_SECOND;
		UnicodeString text;
		text.format(L"%d.%d\x00D7", tenths / 10, tenths % 10);
		GadgetButtonSetText(buttonSpeed[i], text);
	}

	OptionPreferences optionPref;
	s_difficulty = optionPref.getCampaignDifficulty();
	if (s_difficulty < DIFFICULTY_EASY || s_difficulty > DIFFICULTY_HARD)
		s_difficulty = DIFFICULTY_NORMAL;
	updateDifficultyButtons();
	updateSpeedButtons();

	// return to the tab we left from (after a mission), else the requested or remembered one
	if (initialTab < 0 && s_currentTab >= 0 && s_tabCampaign[s_currentTab])
		initialTab = s_currentTab;
	if (initialTab < 0)
	{
		for (t = HUB_NUM_TABS - 1; t >= 0; --t)
		{
			if (s_tabCampaign[t])
				initialTab = t;
		}
	}
	s_initialCampaign.clear();

	const Int keepMission = s_selectedMission;
	const Int keepTab = s_currentTab;
	selectTab(initialTab);
	if (keepTab == initialTab && keepMission >= 0 && keepMission < s_missionCount && s_missionUnlocked[keepMission])
		selectMission(keepMission);

	layout->hide( FALSE );
	if (parentMenu)
		TheWindowManager->winSetFocus( parentMenu );

	GameWindow *gadgetParent = findChild("GadgetParent");
	if (gadgetParent)
		gadgetParent->winHide(TRUE);
	s_fadeDelay = 2;	// same two-update delay as the challenge menu, so the shell settles first
	s_isShuttingDown = FALSE;
}

void CampaignHubMenuUpdate( WindowLayout *layout, void *userData )
{
	if (s_fadeDelay > 0 && --s_fadeDelay == 0)
		TheTransitionHandler->setGroup(HUB_FADE_GROUP);

	if (s_isShuttingDown && TheShell->isAnimFinished() && TheTransitionHandler->isFinished())
	{
		s_isShuttingDown = FALSE;
		TheShell->shutdownComplete( layout );
	}
}

void CampaignHubMenuShutdown( WindowLayout *layout, void *userData )
{
	const Bool popImmediate = userData ? *(Bool *)userData : TRUE;
	if (popImmediate)
	{
		s_fadeDelay = 0;
		s_isShuttingDown = FALSE;
		layout->hide( TRUE );
		TheShell->shutdownComplete( layout );
		return;
	}
	s_fadeDelay = 0;
	TheTransitionHandler->reverse(HUB_FADE_GROUP);
	s_isShuttingDown = TRUE;
}

WindowMsgHandledType CampaignHubMenuInput( GameWindow *window, UnsignedInt msg, WindowMsgData mData1, WindowMsgData mData2 )
{
	if (msg == GWM_CHAR)
	{
		UnsignedByte key = mData1;
		UnsignedByte state = mData2;
		if (key == KEY_ESC)
		{
			if (BitIsSet(state, KEY_STATE_UP) && buttonBack)
				TheWindowManager->winSendSystemMsg( window, GBM_SELECTED, (WindowMsgData)buttonBack, buttonBackID );
			return MSG_HANDLED;
		}
	}
	return MSG_IGNORED;
}

WindowMsgHandledType CampaignHubMenuSystem( GameWindow *window, UnsignedInt msg, WindowMsgData mData1, WindowMsgData mData2 )
{
	switch (msg)
	{
		case GWM_CREATE:
		case GWM_DESTROY:
			break;

		case GWM_INPUT_FOCUS:
		{
			if (mData1 == TRUE)
				*(Bool *)mData2 = TRUE;
			return MSG_HANDLED;
		}

		case GLM_SELECTED:
		{
			GameWindow *control = (GameWindow *)mData1;
			if (control && control->winGetWindowId() == listMissionsID)
			{
				Int row = (Int)mData2;
				if (row >= 0 && row < s_missionCount && row != s_selectedMission)
				{
					s_selectedMission = row;
					updateMissionDetails();
				}
			}
			break;
		}

		case GLM_DOUBLE_CLICKED:
		{
			GameWindow *control = (GameWindow *)mData1;
			if (control && control->winGetWindowId() == listMissionsID)
			{
				Int row = (Int)mData2;
				if (row >= 0 && row < s_missionCount)
				{
					s_selectedMission = row;
					updateMissionDetails();
					startSelectedMission();
				}
			}
			break;
		}

		case GBM_SELECTED:
		{
			GameWindow *control = (GameWindow *)mData1;
			Int controlID = control->winGetWindowId();

			if (controlID == buttonBackID)
			{
				TheShell->pop();
				return MSG_HANDLED;
			}
			if (controlID == buttonPlayID)
			{
				startSelectedMission();
				return MSG_HANDLED;
			}
			for (Int t = 0; t < HUB_NUM_TABS; ++t)
			{
				if (controlID == buttonTabID[t])
				{
					selectTab(t);
					return MSG_HANDLED;
				}
			}
			for (Int d = 0; d < HUB_NUM_DIFFICULTIES; ++d)
			{
				if (controlID == buttonDifficultyID[d])
				{
					s_difficulty = DIFFICULTY_EASY + d;
					updateDifficultyButtons();
					updateBestLine();
					return MSG_HANDLED;
				}
			}
			for (Int i = 0; i < HUB_NUM_SPEEDS; ++i)
			{
				if (controlID == buttonSpeedID[i])
				{
					setCampaignGameSpeedFps(ChallengeSpeedPresetFps[i]);
					updateSpeedButtons();
					return MSG_HANDLED;
				}
			}
			break;
		}

		default:
			return MSG_IGNORED;
	}
	return MSG_HANDLED;
}
