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
#include "GameClient/GameText.h"
#include "GameClient/GameWindowManager.h"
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

void campaignProgressRecordVictory( const AsciiString& campaign, const AsciiString& mission, Int difficulty )
{
	if (campaign.isEmpty() || mission.isEmpty())
		return;
	if (difficulty < DIFFICULTY_EASY || difficulty > DIFFICULTY_HARD)
		return;
	CampaignProgressPrefs prefs;
	const AsciiString key = progressKey(campaign, mission);
	Int best = prefs.getInt(key, CAMPAIGN_PROGRESS_NONE);
	if (difficulty > best)
	{
		prefs.setInt(key, difficulty);
		prefs.write();
	}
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
// Screen state
//-------------------------------------------------------------------------------------------------
enum { HUB_NUM_TABS = 6, HUB_MAX_MISSIONS = 32, HUB_NUM_DIFFICULTIES = 3 };

// Original Generals campaigns first, then Zero Hour (Campaign.ini names). Missing campaigns are hidden.
static const char *const s_tabCampaignNames[HUB_NUM_TABS] = { "GEN_USA", "GEN_CHINA", "GEN_GLA", "USA", "China", "GLA" };

static Campaign *s_tabCampaign[HUB_NUM_TABS];
static Int s_currentTab = -1;

static Mission *s_missions[HUB_MAX_MISSIONS];
static Int s_missionBest[HUB_MAX_MISSIONS];
static Bool s_missionUnlocked[HUB_MAX_MISSIONS];
static Int s_missionCount = 0;
static Int s_selectedMission = -1;
static Int s_difficulty = DIFFICULTY_NORMAL;

static GameWindow *parentMenu = nullptr;
static GameWindow *buttonPlay = nullptr;
static GameWindow *buttonBack = nullptr;
static GameWindow *listMissions = nullptr;
static GameWindow *listBriefing = nullptr;
static GameWindow *textMissionTitle = nullptr;
static GameWindow *textBest = nullptr;
static GameWindow *textProgress = nullptr;
static GameWindow *buttonTab[HUB_NUM_TABS];
static GameWindow *radioDifficulty[HUB_NUM_DIFFICULTIES];

static NameKeyType buttonPlayID = NAMEKEY_INVALID;
static NameKeyType buttonBackID = NAMEKEY_INVALID;
static NameKeyType listMissionsID = NAMEKEY_INVALID;
static NameKeyType buttonTabID[HUB_NUM_TABS];
static NameKeyType radioDifficultyID[HUB_NUM_DIFFICULTIES];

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

static void updateDifficultyRadios()
{
	for (Int d = 0; d < HUB_NUM_DIFFICULTIES; ++d)
	{
		if (radioDifficulty[d] && d == s_difficulty)
			GadgetRadioSetSelection(radioDifficulty[d], FALSE);
	}
}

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

	if (listBriefing)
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

		for (Int i = 0; i < MAX_OBJECTIVE_LINES; ++i)
		{
			if (mission->m_missionObjectivesLabel[i].isEmpty())
				continue;
			line = TheGameText->fetch(mission->m_missionObjectivesLabel[i], &exists);
			if (exists && !line.isEmpty())
				GadgetListBoxAddEntryText(listBriefing, line, COLOR_INFO, -1, 0);
		}
	}

	UnicodeString best;
	if (!s_missionUnlocked[s_selectedMission])
		best = TheGameText->FETCH_OR_SUBSTITUTE("HUB:Locked", L"Locked: beat the previous mission first");
	else if (s_missionBest[s_selectedMission] == CAMPAIGN_PROGRESS_NONE)
		best = TheGameText->FETCH_OR_SUBSTITUTE("HUB:NotBeaten", L"Not beaten yet");
	else
		best.format(TheGameText->FETCH_OR_SUBSTITUTE("HUB:BestResult", L"Beaten on: %s").str(), difficultyName(s_missionBest[s_selectedMission]).str());
	if (textBest)
		GadgetStaticTextSetText(textBest, best);

	if (buttonPlay)
		buttonPlay->winEnable(s_missionUnlocked[s_selectedMission]);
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
	{
		if (buttonTab[t])
			GadgetCheckLikeButtonSetVisualCheck(buttonTab[t], t == tab);
	}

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
			GadgetButtonEnableCheckLike(buttonTab[t], TRUE, FALSE);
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

	static const char *const radioNames[HUB_NUM_DIFFICULTIES] = { "RadioEasy", "RadioNormal", "RadioHard" };
	for (Int d = 0; d < HUB_NUM_DIFFICULTIES; ++d)
	{
		radioDifficulty[d] = findChild(radioNames[d], &radioDifficultyID[d]);
	}

	OptionPreferences optionPref;
	s_difficulty = optionPref.getCampaignDifficulty();
	if (s_difficulty < DIFFICULTY_EASY || s_difficulty > DIFFICULTY_HARD)
		s_difficulty = DIFFICULTY_NORMAL;
	updateDifficultyRadios();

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
}

void CampaignHubMenuUpdate( WindowLayout *layout, void *userData )
{
}

void CampaignHubMenuShutdown( WindowLayout *layout, void *userData )
{
	layout->hide( TRUE );
	TheShell->shutdownComplete( layout );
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
				if (controlID == radioDifficultyID[d])
				{
					s_difficulty = DIFFICULTY_EASY + d;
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
