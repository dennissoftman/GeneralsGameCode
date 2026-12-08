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

////////////////////////////////////////////////////////////////////////////////
//																																						//
//  (c) 2001-2003 Electronic Arts Inc.																				//
//																																						//
////////////////////////////////////////////////////////////////////////////////

///////////////////////////////////////////////////////////////////////////////////////
// FILE: ChallengeMenu.cpp
// Author: Steve Copeland, May 2003
// Description: General's Challenge Mode Menu
///////////////////////////////////////////////////////////////////////////////////////

#include "PreRTS.h"	// This must go first in EVERY cpp file in the GameEngine

#include "Common/FileSystem.h"
#include "Common/GameEngine.h"
//#include "Common/GameLOD.h"
#include "Common/GameState.h"
#include "Common/PlayerTemplate.h"
#include "Common/RandomValue.h"
#include "Common/Recorder.h"
#include "Common/SkirmishBattleHonors.h"
#include "Common/version.h"
#include "GameClient/CampaignManager.h"
#include "GameClient/ChallengeGenerals.h"
#include "GameClient/ChallengeTour.h"
#include "GameClient/Display.h"
#include "GameClient/Gadget.h"
#include "GameClient/GadgetCheckBox.h"
#include "GameClient/GadgetListBox.h"
#include "GameClient/GadgetPushButton.h"
#include "GameClient/GadgetStaticText.h"
#include "GameClient/GameText.h"
#include "GameClient/GameWindowManager.h"
#include "GameClient/GameWindowTransitions.h"
#include "GameClient/KeyDefs.h"
#include "GameClient/MessageBox.h"
#include "GameClient/Shell.h"
#include "GameClient/WindowLayout.h"
#include "GameClient/WindowVideoManager.h"
#include "GameLogic/GameLogic.h"
#include "GameLogic/ScriptEngine.h"


SkirmishGameInfo *TheChallengeGameInfo = nullptr;

// defines
static const Int DEFAULT_GENERAL = 0;
static const Int TELETYPE_SKIP = 2;

// window ids ------------------------------------------------------------------------------
static NameKeyType parentID = NAMEKEY_INVALID;
static NameKeyType buttonPlayID = NAMEKEY_INVALID;
static NameKeyType buttonBackID = NAMEKEY_INVALID;
static NameKeyType bioPortraitID = NAMEKEY_INVALID;
static NameKeyType bioNameEntryID = NAMEKEY_INVALID;
static NameKeyType bioDOBEntryID = NAMEKEY_INVALID;
static NameKeyType bioBirthplaceEntryID = NAMEKEY_INVALID;
static NameKeyType bioStrategyEntryID = NAMEKEY_INVALID;
static NameKeyType buttonGeneralPositionID[NUM_GENERALS] = {NAMEKEY_INVALID};
static NameKeyType backdropID = NAMEKEY_INVALID;
static NameKeyType bioParentID = NAMEKEY_INVALID;
static NameKeyType buttonSpeedID = NAMEKEY_INVALID;	// ChallengeOps, optional in the .wnd

// window pointers --------------------------------------------------------------------------------
static GameWindow *parentMenu = nullptr;
static GameWindow *buttonPlay = nullptr;
static GameWindow *buttonBack = nullptr;
static GameWindow *bioPortrait = nullptr;
static GameWindow *bioLine1Entry = nullptr;
static GameWindow *bioLine2Entry = nullptr;
static GameWindow *bioLine3Entry = nullptr;
static GameWindow *bioLine4Entry = nullptr;
static GameWindow *buttonGeneralPosition[NUM_GENERALS] = {nullptr};
static GameWindow *backdrop = nullptr;
static GameWindow *bioParent = nullptr;

// ChallengeOps: optional windows, the menu still works with the original ChallengeMenu.wnd
static GameWindow *buttonSpeed = nullptr;
static GameWindow *bioCompletedEntry = nullptr;
static GameWindow *bioLabel[4] = { nullptr, nullptr, nullptr, nullptr };	// row labels, top to bottom (optional)
static GameWindow *completedBadge[NUM_GENERALS] = {nullptr};
static Int bestCompletedDifficulty[NUM_GENERALS];	// -1 = not completed

// ChallengeOps Nation Tour: optional windows and state
static NameKeyType buttonModeID = NAMEKEY_INVALID;
static NameKeyType buttonAbandonID = NAMEKEY_INVALID;
static NameKeyType buttonResetID = NAMEKEY_INVALID;
static NameKeyType tourRosterID[TOUR_ROSTER_SIZE] = {NAMEKEY_INVALID};
static GameWindow *buttonMode = nullptr;
static GameWindow *buttonAbandon = nullptr;
static GameWindow *buttonReset = nullptr;
static GameWindow *tourRoster[TOUR_ROSTER_SIZE] = {nullptr};
static NameKeyType buttonSpoilID[2] = {NAMEKEY_INVALID, NAMEKEY_INVALID};
static GameWindow *buttonSpoil[2] = {nullptr, nullptr};	// spoils of war: the two rewards (optional in the .wnd)
static Bool tourMode = FALSE;
static Bool tourAbandonArmed = FALSE;
static Bool tourResetArmed = FALSE;
static Bool tourRosterUpdating = FALSE;
static Int tourPickedNation = TOUR_NATION_NONE;	// nation picked before the tour starts
static Int tourDeployed = -1;										// general picked to fight the next battle
static Int slotTarget[NUM_GENERALS];						// tour general shown by each position button
static Int slotNation[NUM_GENERALS];						// nation shown by each position button (nation pick)
static Int slotHomeSize[NUM_GENERALS];
static Bool slotHomeSaved = FALSE;
static ICoord2D slotHomePos[NUM_GENERALS];
static ICoord2D badgeHomePos[NUM_GENERALS];
static ICoord2D badgeOffset[NUM_GENERALS];			// badge position relative to the button centre
static void tourShowBio( Int buttonIndex );

//static NameKeyType testWinID = NAMEKEY_INVALID;
//static GameWindow *testWin = nullptr;
static WindowVideoManager *wndVideoManager = nullptr;

//
static Int	initialGadgetDelay = 2;
static Bool justEntered = FALSE;
static Bool isShuttingDown = FALSE;

static Int lastButtonIndex = -1;
Int lastHilitedIndex = -1;
Bool isAutoSelecting = FALSE;

// for use by the teletype style bio text display
UnicodeString bioLine1;
UnicodeString bioLine2;
UnicodeString bioLine3;
UnicodeString bioLine4;
UnicodeString bioLine1Readout;
UnicodeString bioLine2Readout;
UnicodeString bioLine3Readout;
UnicodeString bioLine4Readout;
Int bioTextPosition = 0;
Int bioTotalLength = 0;

// for use by the intro animation
static Int buttonSequenceStep = 0;

// audio
AudioHandle lastSelectionSound = 0;
AudioHandle lastPreviewSound = 0;
static Int introAudioMagicNumber = 0;
static Bool hasPlayedIntroAudio = FALSE;


//-------------------------------------------------------------------------------------------------
// ChallengeOps: completion marks and game speed
//-------------------------------------------------------------------------------------------------
static void updateCompletionState()
{
	const GeneralPersona* generals = TheChallengeGenerals->getChallengeGenerals();
	SkirmishBattleHonors stats;
	for (Int i = 0; i < NUM_GENERALS; i++)
	{
		bestCompletedDifficulty[i] = -1;
		const AsciiString& campaign = generals[i].getCampaign();
		if (!campaign.isEmpty())
		{
			for (Int diff = DIFFICULTY_HARD; diff >= DIFFICULTY_EASY; --diff)
			{
				if (stats.getInt(getChallengeCompletionKey(campaign, diff), 0) != 0)
				{
					bestCompletedDifficulty[i] = diff;
					break;
				}
			}
		}

		if (completedBadge[i])
		{
			Bool show = generals[i].isStartingEnabled() && bestCompletedDifficulty[i] >= 0;
			if (show)
			{
				// one, two or three veterancy chevrons for easy, normal, hard
				AsciiString imageName;
				imageName.format("SSChevron%dS", bestCompletedDifficulty[i] - DIFFICULTY_EASY + 1);
				const Image *image = TheMappedImageCollection->findImageByName(imageName);
				completedBadge[i]->winSetEnabledImage(0, image);
				completedBadge[i]->winSetStatus(WIN_STATUS_IMAGE);
				show = image != nullptr;
			}
			completedBadge[i]->winHide(!show);
		}
	}
}

static UnicodeString getCompletionText( Int buttonIndex )
{
	if (buttonIndex < 0 || buttonIndex >= NUM_GENERALS || bestCompletedDifficulty[buttonIndex] < 0)
		return UnicodeString::TheEmptyString;

	const char *difficultyLabel = "GUI:EasyCaps";
	if (bestCompletedDifficulty[buttonIndex] == DIFFICULTY_NORMAL)
		difficultyLabel = "GUI:MediumDifficultyCaps";
	else if (bestCompletedDifficulty[buttonIndex] == DIFFICULTY_HARD)
		difficultyLabel = "GUI:HardCaps";

	UnicodeString text;
	text.format(L"%ls %ls",
		TheGameText->FETCH_OR_SUBSTITUTE("OPS:CompletedOn", L"Completed:").str(),
		TheGameText->fetch(difficultyLabel).str());
	return text;
}

static void updateSpeedButtonText()
{
	if (!buttonSpeed)
		return;
	const Int fps = getChallengeGameSpeedFps();
	const Int tenths = (fps * 10 + LOGICFRAMES_PER_SECOND / 2) / LOGICFRAMES_PER_SECOND;
	UnicodeString text;
	text.format(L"%ls %d.%d\x00D7",
		TheGameText->FETCH_OR_SUBSTITUTE("OPS:GameSpeed", L"Speed:").str(), tenths / 10, tenths % 10);
	GadgetButtonSetText(buttonSpeed, text);
}

static void cycleGameSpeed()
{
	const Int fps = getChallengeGameSpeedFps();
	Int next = ChallengeSpeedPresetFps[0];
	for (Int i = 0; i < CHALLENGE_SPEED_PRESET_COUNT; i++)
	{
		if (ChallengeSpeedPresetFps[i] > fps)
		{
			next = ChallengeSpeedPresetFps[i];
			break;
		}
	}
	setChallengeGameSpeedFps(next);
	updateSpeedButtonText();
}

//-------------------------------------------------------------------------------------------------
// returns the index of the General Position button selected, or -1 if not found
//-------------------------------------------------------------------------------------------------
Int findPositionButton( Int controlID )
{
	for (Int i = 0; i < NUM_GENERALS; i++)
	{
		if (controlID == buttonGeneralPositionID[i])
			return i;
	}
	return -1;
}


//-------------------------------------------------------------------------------------------------
// enable the appropriate buttons, make sure they aren't hidden, and set the correct images
//-------------------------------------------------------------------------------------------------
void setEnabledButtons()
{
	for (Int i = 0; i < NUM_GENERALS; i++)
	{
		const GeneralPersona* generals = TheChallengeGenerals->getChallengeGenerals();
		buttonGeneralPosition[i]->winEnable(generals[i].isStartingEnabled());
		buttonGeneralPosition[i]->winHide(! generals[i].isStartingEnabled());

		Int templateNum = ThePlayerTemplateStore->getTemplateNumByName(generals[i].getPlayerTemplateName());
		const PlayerTemplate *playerTemplate = ThePlayerTemplateStore->getNthPlayerTemplate(templateNum);
		if (playerTemplate)
		{
			const Image *enabledImage = TheMappedImageCollection->findImageByName( playerTemplate->getMedallionNormal() );
			GadgetCheckBoxSetEnabledImage( buttonGeneralPosition[i], enabledImage );
			if (enabledImage)
			{
				// ChallengeOps: the image's pixel width doesn't scale with the screen resolution (tiny at 4K).
				// Keep the medallion square and centred on its .wnd rect, which is already scaled.
				Int x, y, w, h;
				buttonGeneralPosition[i]->winGetPosition( &x, &y );
				buttonGeneralPosition[i]->winGetSize( &w, &h );
				const Int side = (w < h) ? w : h;
				buttonGeneralPosition[i]->winSetPosition( x + (w - side) / 2, y + (h - side) / 2 );
				buttonGeneralPosition[i]->winSetSize( side, side );
			}

			const Image *selectedImage = TheMappedImageCollection->findImageByName( playerTemplate->getMedallionSelected() );
			GadgetCheckBoxSetHiliteUncheckedBoxImage( buttonGeneralPosition[i], selectedImage);
			GadgetCheckBoxSetDisabledUncheckedBoxImage( buttonGeneralPosition[i], selectedImage);

			const Image *hilitedImage = TheMappedImageCollection->findImageByName( playerTemplate->getMedallionHilite() );
			GadgetCheckBoxSetHiliteImage( buttonGeneralPosition[i], hilitedImage);
		}
	}
}


//-------------------------------------------------------------------------------------------------
// sets the appropriate campaign for the chosen general
//-------------------------------------------------------------------------------------------------
void setGeneralCampaign( Int buttonIndex )
{
	if (buttonIndex < 0 || buttonIndex >= NUM_GENERALS)
		return;

	// determine which general and player template is selected and store it
	const GeneralPersona* generals = TheChallengeGenerals->getChallengeGenerals();
	TheCampaignManager->setCampaign(generals[buttonIndex].getCampaign());
	Int templateNum = ThePlayerTemplateStore->getTemplateNumByName(generals[buttonIndex].getPlayerTemplateName());
	TheChallengeGenerals->setCurrentPlayerTemplateNum(templateNum);

	// set up the skirmish games single player slot
	GameSlot slot;
	const PlayerTemplate *playerTemplate = ThePlayerTemplateStore->getNthPlayerTemplate(templateNum);
	slot.setState(SLOT_PLAYER, playerTemplate->getDisplayName());
	slot.setPlayerTemplate(templateNum);
	TheChallengeGameInfo->setSlot(0, slot);
}


//-------------------------------------------------------------------------------------------------
// set the appropriate bio for the given general and initialize the bio windows
//-------------------------------------------------------------------------------------------------
void setGeneralBio( Int buttonIndex )
{
	if (tourMode)
	{
		tourShowBio(buttonIndex);
		return;
	}

	if (buttonIndex < 0 || buttonIndex >= NUM_GENERALS)
		return;

	// this is hidden until the a bio is set
	// @todo: use a fancy transition
	bioParent->winHide(FALSE);

	const GeneralPersona* generals = TheChallengeGenerals->getChallengeGenerals();
	const Image *image = generals[buttonIndex].getBioPortraitSmall();
	bioPortrait->winSetEnabledImage( 0, image );
	bioPortrait->winSetStatus( WIN_STATUS_IMAGE );

	bioTextPosition = 0;
	bioLine1 = TheGameText->fetch(generals[buttonIndex].getBioName());
	bioLine2 = TheGameText->fetch(generals[buttonIndex].getBioRank());
	bioLine3 = TheGameText->fetch(generals[buttonIndex].getBioBranch());
	bioLine4 = TheGameText->fetch(generals[buttonIndex].getBioStrategy());
	bioTotalLength = bioLine1.getLength() + bioLine2.getLength() + bioLine3.getLength() + bioLine4.getLength();

	// clear the bio readout text, because updateBio likes it that way
	GadgetStaticTextSetText(bioLine1Entry, UnicodeString::TheEmptyString);
	GadgetStaticTextSetText(bioLine2Entry, UnicodeString::TheEmptyString);
	GadgetStaticTextSetText(bioLine3Entry, UnicodeString::TheEmptyString);
	GadgetStaticTextSetText(bioLine4Entry, UnicodeString::TheEmptyString);

	if (bioCompletedEntry)
		GadgetStaticTextSetText(bioCompletedEntry, getCompletionText(buttonIndex));
}

//-------------------------------------------------------------------------------------------------
// update the intro button sequence UNFINISHED
//-------------------------------------------------------------------------------------------------
void updateButtonSequence(Int stepsPerUpdate)
{
	const static Int cleanupStates = 2;
	if (buttonSequenceStep > NUM_GENERALS + cleanupStates)
		return;

	const GeneralPersona* generals = TheChallengeGenerals->getChallengeGenerals();

	for (Int i = 0; i < stepsPerUpdate; i++)
	{
		// selected look
		Int pos = buttonSequenceStep;
		if (pos < NUM_GENERALS && !buttonGeneralPosition[pos]->winIsHidden())
		{
			Int templateNum = ThePlayerTemplateStore->getTemplateNumByName(generals[pos].getPlayerTemplateName());
			const PlayerTemplate *playerTemplate = ThePlayerTemplateStore->getNthPlayerTemplate(templateNum);
			if (playerTemplate)
				GadgetCheckBoxSetEnabledImage( buttonGeneralPosition[pos], TheMappedImageCollection->findImageByName( playerTemplate->getMedallionSelected() ) );
		}

		// mouseover look
		if (--pos > 0 && pos < NUM_GENERALS && !buttonGeneralPosition[pos]->winIsHidden())
		{
			Int templateNum = ThePlayerTemplateStore->getTemplateNumByName(generals[pos].getPlayerTemplateName());
			const PlayerTemplate *playerTemplate = ThePlayerTemplateStore->getNthPlayerTemplate(templateNum);
			if (playerTemplate)
				GadgetCheckBoxSetEnabledImage( buttonGeneralPosition[pos], TheMappedImageCollection->findImageByName( playerTemplate->getMedallionHilite() ) );
		}

		// regular look
		if (--pos > 0 && pos < NUM_GENERALS && !buttonGeneralPosition[pos]->winIsHidden())
		{
			Int templateNum = ThePlayerTemplateStore->getTemplateNumByName(generals[pos].getPlayerTemplateName());
			const PlayerTemplate *playerTemplate = ThePlayerTemplateStore->getNthPlayerTemplate(templateNum);
			if (playerTemplate)
				GadgetCheckBoxSetEnabledImage( buttonGeneralPosition[pos], TheMappedImageCollection->findImageByName( playerTemplate->getMedallionNormal() ) );
		}

		buttonSequenceStep++;
	}
}

//-------------------------------------------------------------------------------------------------
// update the general's bio, teletype style, call this as often as you want frames advanced
// NOTE: static text windows must be initialized to empty before calling
// accepts the number of frames to advance
// returns TRUE if an update occurred (the update was necessary)
//-------------------------------------------------------------------------------------------------
Bool updateBio(Int frames)
{
	Bool ret = FALSE;

	for (Int i = 0; i < frames; i++)
	{
		if (bioTextPosition < bioTotalLength)
		{
			UnicodeString text;
			WideChar wChar;
			GameWindow *window;
			if (bioTextPosition < bioLine1.getLength())
			{
				text = GadgetStaticTextGetText(bioLine1Entry);
				wChar = bioLine1.getCharAt(bioTextPosition);
				window = bioLine1Entry;
			}
			else if (bioTextPosition < bioLine1.getLength() + bioLine2.getLength())
			{
				text = GadgetStaticTextGetText(bioLine2Entry);
				wChar = bioLine2.getCharAt(bioTextPosition - bioLine1.getLength());
				window = bioLine2Entry;
			}
			else if (bioTextPosition < bioLine1.getLength() + bioLine2.getLength() + bioLine3.getLength())
			{
				text = GadgetStaticTextGetText(bioLine3Entry);
				wChar = bioLine3.getCharAt(bioTextPosition - bioLine1.getLength() - bioLine2.getLength());
				window = bioLine3Entry;
			}
			else
			{
				text = GadgetStaticTextGetText(bioLine4Entry);
				wChar = bioLine4.getCharAt(bioTextPosition - bioLine1.getLength() - bioLine2.getLength() - bioLine3.getLength());
				window = bioLine4Entry;
			}

			text.concat(wChar);
			GadgetStaticTextSetText(window, text);
			bioTextPosition++;
			ret = TRUE;
		}
	}

	return ret;
}


//-------------------------------------------------------------------------------------------------
// ChallengeOps Nation Tour
//-------------------------------------------------------------------------------------------------
static const GeneralPersona *tourPersona( Int general )
{
	if (general < 0 || general >= tourGeneralCount())
		return nullptr;
	return TheChallengeGenerals->getGeneralByTemplateName( tourGeneral(general).templateName );
}

static UnicodeString tourGeneralName( Int general )
{
	const GeneralPersona *persona = tourPersona(general);
	return persona ? TheGameText->fetch(persona->getBioName()) : UnicodeString::TheEmptyString;
}

static UnicodeString tourNationName( Int nation )
{
	switch (nation)
	{
		case TOUR_NATION_USA: return TheGameText->FETCH_OR_SUBSTITUTE("TOUR:Nation0", L"USA");
		case TOUR_NATION_CHINA: return TheGameText->FETCH_OR_SUBSTITUTE("TOUR:Nation1", L"China");
		case TOUR_NATION_GLA: return TheGameText->FETCH_OR_SUBSTITUTE("TOUR:Nation2", L"GLA");
	}
	return UnicodeString::TheEmptyString;
}

static Int tourTargetCountForNation( Int nation )
{
	Int n = 0;
	for (Int g = 0; g < tourGeneralCount(); g++)
	{
		Int x, y;
		if (tourGeneral(g).nation != TOUR_NATION_BOSS && tourGeneral(g).hasMap && tourTargetPosition(nation, g, &x, &y))
			n++;
	}
	return n;
}

static void tourSetMedallionImages( GameWindow *button, const char *templateName, const char *fallbackImage )
{
	const Image *normal = nullptr;
	const Image *selected = nullptr;
	const Image *hilite = nullptr;
	if (templateName)
	{
		const PlayerTemplate *playerTemplate = ThePlayerTemplateStore->getNthPlayerTemplate(
			ThePlayerTemplateStore->getTemplateNumByName(templateName));
		if (playerTemplate && playerTemplate->getMedallionNormal().isNotEmpty())
		{
			normal = TheMappedImageCollection->findImageByName(playerTemplate->getMedallionNormal());
			selected = TheMappedImageCollection->findImageByName(playerTemplate->getMedallionSelected());
			hilite = TheMappedImageCollection->findImageByName(playerTemplate->getMedallionHilite());
		}
		if (normal == nullptr && fallbackImage)
		{
			// Gen. Leang has no medallion: use his portrait
			normal = selected = hilite = TheMappedImageCollection->findImageByName(fallbackImage);
		}
	}
	GadgetCheckBoxSetEnabledImage( button, normal );
	GadgetCheckBoxSetHiliteUncheckedBoxImage( button, selected );
	GadgetCheckBoxSetDisabledUncheckedBoxImage( button, selected );
	GadgetCheckBoxSetHiliteImage( button, hilite );
}

static void tourSetMedallion( GameWindow *button, Int general )
{
	if (general >= 0)
		tourSetMedallionImages(button, tourGeneral(general).templateName, tourGeneral(general).portrait);
	else
		tourSetMedallionImages(button, nullptr, nullptr);
}

static const char *const TourNationTemplate[TOUR_NATION_COUNT] = { "FactionAmerica", "FactionChina", "FactionGLA" };
static const Int TourNationPos[TOUR_NATION_COUNT][2] = { { 215, 200 }, { 665, 215 }, { 545, 235 } };	// 800x600 layout

static void saveSlotHomes()
{
	for (Int i = 0; i < NUM_GENERALS; i++)
	{
		Int x, y, w, h;
		buttonGeneralPosition[i]->winGetPosition(&x, &y);
		buttonGeneralPosition[i]->winGetSize(&w, &h);
		slotHomePos[i].x = x;
		slotHomePos[i].y = y;
		slotHomeSize[i] = w;
		if (completedBadge[i])
		{
			Int bx, by;
			completedBadge[i]->winGetPosition(&bx, &by);
			badgeHomePos[i].x = bx;
			badgeHomePos[i].y = by;
			badgeOffset[i].x = bx - (x + w / 2);
			badgeOffset[i].y = by - (y + h / 2);
		}
	}
	slotHomeSaved = TRUE;
}

static void restoreSlotHomes()
{
	if (!slotHomeSaved)
		return;
	for (Int i = 0; i < NUM_GENERALS; i++)
	{
		buttonGeneralPosition[i]->winSetSize(slotHomeSize[i], slotHomeSize[i]);
		buttonGeneralPosition[i]->winSetPosition(slotHomePos[i].x, slotHomePos[i].y);
		if (completedBadge[i])
			completedBadge[i]->winSetPosition(badgeHomePos[i].x, badgeHomePos[i].y);
	}
}

/// centre a position button (and its badge) on a point of the 800x600 layout
static void placeSlot( Int i, Int ux, Int uy, Real scale )
{
	GameWindow *button = buttonGeneralPosition[i];
	if (slotHomeSaved)
	{
		const Int side = REAL_TO_INT(slotHomeSize[i] * scale);
		button->winSetSize(side, side);
	}
	Int px = 0, py = 0;
	if (button->winGetParent())
		button->winGetParent()->winGetScreenPosition(&px, &py);
	const Real sx = (Real)TheDisplay->getWidth() / 800.0f;
	const Real sy = (Real)TheDisplay->getHeight() / 600.0f;
	Int w, h;
	button->winGetSize(&w, &h);
	const Int cx = REAL_TO_INT(ux * sx) - px;
	const Int cy = REAL_TO_INT(uy * sy) - py;
	button->winSetPosition(cx - w / 2, cy - h / 2);
	if (completedBadge[i])
		completedBadge[i]->winSetPosition(cx + badgeOffset[i].x, cy + badgeOffset[i].y);
}

/// hideLabelRows: bit k hides the label of row k (top to bottom) even when the row has text
static void tourSetBio( const char *portrait, const UnicodeString& l1, const UnicodeString& l2,
	const UnicodeString& l3, const UnicodeString& l4, const UnicodeString& status, UnsignedInt hideLabelRows = 0 )
{
	bioParent->winHide(FALSE);
	bioPortrait->winSetEnabledImage( 0, portrait ? TheMappedImageCollection->findImageByName(portrait) : nullptr );
	bioPortrait->winSetStatus( WIN_STATUS_IMAGE );
	bioTextPosition = 0;
	bioLine1 = l1;
	bioLine2 = l2;
	bioLine3 = l3;
	bioLine4 = l4;
	bioTotalLength = bioLine1.getLength() + bioLine2.getLength() + bioLine3.getLength() + bioLine4.getLength();
	GadgetStaticTextSetText(bioLine1Entry, UnicodeString::TheEmptyString);
	GadgetStaticTextSetText(bioLine2Entry, UnicodeString::TheEmptyString);
	GadgetStaticTextSetText(bioLine3Entry, UnicodeString::TheEmptyString);
	GadgetStaticTextSetText(bioLine4Entry, UnicodeString::TheEmptyString);
	if (bioCompletedEntry)
		GadgetStaticTextSetText(bioCompletedEntry, status);
	// rows top to bottom show line 3, 1, 2, 4: hide the label of an empty row
	const UnicodeString *rowText[4] = { &bioLine3, &bioLine1, &bioLine2, &bioLine4 };
	for (Int k = 0; k < 4; k++)
		if (bioLabel[k])
			bioLabel[k]->winHide(rowText[k]->isEmpty() || (hideLabelRows & (1u << k)) != 0);
}

static UnicodeString tourStatusText()
{
	UnicodeString text;
	switch (tourStatus())
	{
		case TOUR_STATUS_ACTIVE:
		{
			text.format(TheGameText->FETCH_OR_SUBSTITUTE("TOUR:Status", L"%ls: lives %d/3, targets left %d"),
				tourNationName(tourNation()).str(), tourLivesLeft(), tourTargetsLeft() + (tourIsBeaten(tourGeneralCount() - 1) ? 0 : 1));
			break;
		}
		case TOUR_STATUS_WON: text = TheGameText->FETCH_OR_SUBSTITUTE("TOUR:Won", L"TOUR COMPLETE"); break;
		case TOUR_STATUS_LOST: text = TheGameText->FETCH_OR_SUBSTITUTE("TOUR:Lost", L"TOUR FAILED"); break;
		default: break;	// the bio rows already say "pick a nation"
	}
	return text;
}

// ---- spoils of war ----------------------------------------------------------------------------
static const char *const TourSpoilKey[TOUR_SPOIL_COUNT] = { "MONEY", "VETERANS", "POINTS", "REVIVE" };

static UnicodeString tourSpoilButtonText( Int spoil )
{
	UnicodeString text;
	if (spoil <= TOUR_SPOIL_NONE || spoil >= TOUR_SPOIL_COUNT)
		return text;
	AsciiString label;
	label.format("TOUR:Spoil_%s", TourSpoilKey[spoil]);
	if (spoil == TOUR_SPOIL_MONEY)
		text.format(TheGameText->FETCH_OR_SUBSTITUTE(label.str(), L"+$%d"), (Int)TOUR_SPOIL_MONEY_AMOUNT);
	else
		text = TheGameText->fetch(label);
	return text;
}

static UnicodeString tourSpoilDescription( Int spoil )
{
	UnicodeString text;
	if (spoil <= TOUR_SPOIL_NONE || spoil >= TOUR_SPOIL_COUNT)
		return text;
	AsciiString label;
	label.format("TOUR:SpoilDesc_%s", TourSpoilKey[spoil]);
	if (spoil == TOUR_SPOIL_MONEY)
		text.format(TheGameText->fetch(label).str(), (Int)TOUR_SPOIL_MONEY_AMOUNT);
	else if (spoil == TOUR_SPOIL_REVIVE)
		text.format(TheGameText->fetch(label).str(), tourGeneralName(tourReviveGeneral()).str());
	else
		text = TheGameText->fetch(label);
	return text;
}

/// "Spoils: +$2000, Veterans, +1 point" (empty when nothing was taken)
static UnicodeString tourSpoilsSummary()
{
	UnicodeString parts, part;
	if (tourSpoilMoney() > 0)
	{
		part.format(L"+$%d", tourSpoilMoney());
		parts.concat(part);
	}
	if (tourSpoilVeterans())
	{
		if (!parts.isEmpty())
			parts.concat(L", ");
		parts.concat(TheGameText->FETCH_OR_SUBSTITUTE("TOUR:SpoilsVeterans", L"Veterans"));
	}
	if (tourSpoilPoints() > 0)
	{
		if (!parts.isEmpty())
			parts.concat(L", ");
		part.format(TheGameText->FETCH_OR_SUBSTITUTE("TOUR:SpoilsPoints", L"+%d general points"), tourSpoilPoints());
		parts.concat(part);
	}
	UnicodeString text;
	if (!parts.isEmpty())
		text.format(TheGameText->FETCH_OR_SUBSTITUTE("TOUR:SpoilsSummary", L"Spoils: %ls"), parts.str());
	return text;
}

// ---- enemy traits -------------------------------------------------------------------------------
static const char *const TourTraitKey[TOUR_TRAIT_COUNT] = { "WARCHEST", "VETERANS", "FORTIFIED", "HARDENED" };

/// "Enemy: +$5000, Veterans" (empty without traits)
static UnicodeString tourTraitsLine( Int target )
{
	const UnsignedInt traits = tourTargetTraits(target);
	UnicodeString parts, part;
	for (Int t = 0; t < TOUR_TRAIT_COUNT; t++)
	{
		if ((traits & (1u << t)) == 0)
			continue;
		AsciiString label;
		label.format("TOUR:Trait_%s", TourTraitKey[t]);
		if (t == TOUR_TRAIT_WARCHEST)
			part.format(TheGameText->fetch(label).str(), (Int)TOUR_TRAIT_WARCHEST_MONEY);
		else
			part = TheGameText->fetch(label);
		if (!parts.isEmpty())
			parts.concat(L", ");
		parts.concat(part);
	}
	UnicodeString text;
	if (!parts.isEmpty())
		text.format(TheGameText->FETCH_OR_SUBSTITUTE("TOUR:TraitsLine", L"Enemy: %ls"), parts.str());
	return text;
}

/// the bio panel while a reward waits to be picked
static void tourShowSpoilsBio()
{
	UnicodeString first, second;
	first.format(L"1. %ls", tourSpoilDescription(tourSpoilOffer(0)).str());
	second.format(L"2. %ls", tourSpoilDescription(tourSpoilOffer(1)).str());
	tourSetBio(tourGeneral(tourGeneralCount() - 1).portrait,
		first, second,
		TheGameText->FETCH_OR_SUBSTITUTE("TOUR:SpoilsPick", L"Victory! Take one reward for the rest of the tour:"),
		tourSpoilsSummary(),
		TheGameText->FETCH_OR_SUBSTITUTE("TOUR:SpoilsTitle", L"SPOILS OF WAR"),
		0xF);
}

/// the bio panel for a tour target (or the tour overview for -1)
static void tourShowBio( Int buttonIndex )
{
	const Int status = tourStatus();
	const Int target = (buttonIndex >= 0 && buttonIndex < NUM_GENERALS) ? slotTarget[buttonIndex] : -1;
	const Int leang = tourGeneralCount() - 1;

	if (status == TOUR_STATUS_NONE)
	{
		// the hovered nation medallion, else the picked one
		Int nation = (buttonIndex >= 0 && buttonIndex < NUM_GENERALS) ? slotNation[buttonIndex] : -1;
		if (nation < 0)
			nation = tourPickedNation;
		if (nation == TOUR_NATION_NONE)
		{
			tourSetBio(tourGeneral(leang).portrait,
				UnicodeString::TheEmptyString,
				UnicodeString::TheEmptyString,
				TheGameText->FETCH_OR_SUBSTITUTE("TOUR:PickNation", L"Pick a nation on the map"),
				TheGameText->FETCH_OR_SUBSTITUTE("TOUR:Rules", L"3 generals = 3 lives. Each battle offers 2 of them."),
				tourStatusText());
			return;
		}
		UnicodeString line, roster;
		line.format(TheGameText->FETCH_OR_SUBSTITUTE("TOUR:NationLine", L"%ls tour: %d targets, then Gen. Leang"),
			tourNationName(nation).str(), tourTargetCountForNation(nation));
		for (Int r = 0; r < TOUR_ROSTER_SIZE; r++)
		{
			if (r > 0)
				roster.concat(L", ");
			roster.concat(tourGeneralName(tourRosterGeneral(nation, r)));
		}
		tourSetBio(tourGeneral(leang).portrait, roster, UnicodeString::TheEmptyString, line,
			TheGameText->FETCH_OR_SUBSTITUTE("TOUR:Rules", L"3 generals = 3 lives. Each battle offers 2 of them."), tourStatusText());
		return;
	}

	if (tourHasSpoilsChoice())
	{
		tourShowSpoilsBio();
		return;
	}

	if (target < 0 || status != TOUR_STATUS_ACTIVE)
	{
		// overview: who is still standing
		UnicodeString roster;
		for (Int r = 0; r < TOUR_ROSTER_SIZE; r++)
		{
			const Int g = tourRosterGeneral(tourNation(), r);
			if (r > 0)
				roster.concat(L", ");
			roster.concat(tourGeneralName(g));
			if (!tourIsAlive(g))
				roster.concat(TheGameText->FETCH_OR_SUBSTITUTE("TOUR:MarkLost", L" (lost)"));
		}
		const UnicodeString hint = status == TOUR_STATUS_ACTIVE
			? TheGameText->FETCH_OR_SUBSTITUTE("TOUR:PickTarget", L"Pick a target on the map, then your general bottom left.")
			: TheGameText->FETCH_OR_SUBSTITUTE("TOUR:Finished", L"Press NEW TOUR to start again.");
		tourSetBio(tourGeneral(leang).portrait, roster, status == TOUR_STATUS_ACTIVE ? tourSpoilsSummary() : UnicodeString::TheEmptyString, hint,
			TheGameText->FETCH_OR_SUBSTITUTE("TOUR:Rules", L"3 generals = 3 lives. Each battle offers 2 of them."), tourStatusText(),
			1u << 2);	// the spoils row has no label
		return;
	}

	// a target: the deployed general against it
	const GeneralPersona *mine = tourPersona(tourDeployed);
	UnicodeString vs;
	const char *theater = tourTargetTheaterLabel(tourNation(), target);
	vs.format(TheGameText->FETCH_OR_SUBSTITUTE("TOUR:VsLine", L"%ls  -  vs %ls"),
		theater ? TheGameText->fetch(theater).str() : L"", tourGeneralName(target).str());
	UnicodeString status2 = tourStatusText();
	if (tourIsBeaten(target))
		status2 = TheGameText->FETCH_OR_SUBSTITUTE("TOUR:Beaten", L"Defeated");
	else if (!tourIsTargetAvailable(target))
		status2 = TheGameText->FETCH_OR_SUBSTITUTE("TOUR:Locked", L"Finale: beat every other target first");
	// the draft: say who counters this target, when he is offered
	UnicodeString line4 = mine ? TheGameText->fetch(mine->getBioStrategy()) : UnicodeString::TheEmptyString;
	const Int counter = tourCounterGeneral(target);
	if (!tourIsBeaten(target) && tourIsOffered(target, counter))
	{
		line4.format(TheGameText->FETCH_OR_SUBSTITUTE("TOUR:CounterLine", L"Counter: %ls - %ls"),
			tourGeneralName(counter).str(), TheGameText->fetch(tourStrengthLabel(counter)).str());
	}
	// the target's traits take the rank row (no label)
	const UnicodeString traits = tourIsBeaten(target) ? UnicodeString::TheEmptyString : tourTraitsLine(target);
	tourSetBio(tourGeneral(target).portrait,
		mine ? TheGameText->fetch(mine->getBioName()) : TheGameText->FETCH_OR_SUBSTITUTE("TOUR:PickGeneral", L"Pick your general bottom left"),
		!traits.isEmpty() ? traits : (mine ? TheGameText->fetch(mine->getBioRank()) : UnicodeString::TheEmptyString),
		vs,
		line4,
		status2,
		!traits.isEmpty() ? (1u << 2) : 0);
}

static void tourUpdatePlayButton()
{
	Bool canPlay = FALSE;
	if (tourMode)
	{
		const Int status = tourStatus();
		if (status == TOUR_STATUS_NONE)
			canPlay = tourPickedNation != TOUR_NATION_NONE;
		else if (status == TOUR_STATUS_ACTIVE && lastButtonIndex >= 0 && !tourHasSpoilsChoice())
			canPlay = tourIsTargetAvailable(slotTarget[lastButtonIndex]) && tourIsOffered(slotTarget[lastButtonIndex], tourDeployed);
	}
	else
	{
		canPlay = lastButtonIndex >= 0;
	}
	buttonPlay->winHide(!canPlay);
}

/// the target picked on the map, -1 = none
static Int tourSelectedTarget()
{
	if (lastButtonIndex < 0 || lastButtonIndex >= NUM_GENERALS)
		return -1;
	const Int target = slotTarget[lastButtonIndex];
	return tourIsTargetAvailable(target) ? target : -1;
}

/// can this roster general be sent: offered against the picked target (the draft), or alive when no target is picked
static Bool tourRosterUsable( Int general )
{
	const Int target = tourSelectedTarget();
	return target >= 0 ? tourIsOffered(target, general) : tourCanDeploy(general);
}

static void tourSetupRoster()
{
	const Int status = tourStatus();
	if (status == TOUR_STATUS_ACTIVE && !tourRosterUsable(tourDeployed))
	{
		// the counter first, else the first one offered
		const Int counter = tourCounterGeneral(tourSelectedTarget());
		tourDeployed = tourRosterUsable(counter) ? counter : -1;
		for (Int r = 0; r < TOUR_ROSTER_SIZE && tourDeployed < 0; r++)
		{
			const Int g = tourRosterGeneral(tourNation(), r);
			if (tourRosterUsable(g))
				tourDeployed = g;
		}
	}

	tourRosterUpdating = TRUE;
	for (Int r = 0; r < TOUR_ROSTER_SIZE; r++)
	{
		GameWindow *button = tourRoster[r];
		if (button == nullptr)
			continue;
		if (!tourMode || status == TOUR_STATUS_NONE)
		{
			button->winHide(TRUE);
			continue;
		}
		button->winHide(FALSE);
		{
			const Int g = tourRosterGeneral(tourNation(), r);
			tourSetMedallion(button, tourIsAlive(g) ? g : -1);
			button->winEnable(tourRosterUsable(g));
			GadgetCheckBoxSetChecked(button, g == tourDeployed);
		}
	}
	tourRosterUpdating = FALSE;
}

static void tourSetupTargets()
{
	Int i;
	for (i = 0; i < NUM_GENERALS; i++)
	{
		slotTarget[i] = -1;
		slotNation[i] = -1;
		buttonGeneralPosition[i]->winHide(TRUE);
		if (completedBadge[i])
			completedBadge[i]->winHide(TRUE);
	}
	if (tourStatus() == TOUR_STATUS_NONE)
	{
		// pick a nation: large nation medallions on the map
		for (Int n = 0; n < TOUR_NATION_COUNT && n < NUM_GENERALS; n++)
		{
			slotNation[n] = n;
			placeSlot(n, TourNationPos[n][0], TourNationPos[n][1], 2.0f);
			tourSetMedallionImages(buttonGeneralPosition[n], TourNationTemplate[n], nullptr);
			buttonGeneralPosition[n]->winEnable(TRUE);
			buttonGeneralPosition[n]->winHide(FALSE);
		}
		return;
	}

	Int targets[NUM_GENERALS];
	const Int count = tourListTargets(targets, NUM_GENERALS);
	for (i = 0; i < count; i++)
	{
		const Int g = targets[i];
		Int x, y;
		if (!tourTargetPosition(tourNation(), g, &x, &y))
			continue;
		slotTarget[i] = g;
		placeSlot(i, x, y, 1.0f);
		tourSetMedallion(buttonGeneralPosition[i], g);
		buttonGeneralPosition[i]->winEnable(tourIsTargetAvailable(g));
		buttonGeneralPosition[i]->winHide(FALSE);
		if (completedBadge[i] && tourIsBeaten(g))
		{
			const Image *image = TheMappedImageCollection->findImageByName("SSChevron1S");
			completedBadge[i]->winSetEnabledImage(0, image);
			completedBadge[i]->winSetStatus(WIN_STATUS_IMAGE);
			completedBadge[i]->winHide(image == nullptr);
		}
	}
}

static void tourUpdateModeButtons()
{
	if (buttonMode)
	{
		GadgetButtonSetText(buttonMode, tourMode
			? TheGameText->FETCH_OR_SUBSTITUTE("TOUR:ButtonOps", L"OPERATIONS")
			: TheGameText->FETCH_OR_SUBSTITUTE("TOUR:ButtonTour", L"NATION TOUR"));
	}
	if (buttonAbandon)
	{
		const Int status = tourStatus();
		buttonAbandon->winHide(!tourMode || status == TOUR_STATUS_NONE || tourHasSpoilsChoice());
		if (status == TOUR_STATUS_ACTIVE)
		{
			GadgetButtonSetText(buttonAbandon, tourAbandonArmed
				? TheGameText->FETCH_OR_SUBSTITUTE("TOUR:Confirm", L"CONFIRM?")
				: TheGameText->FETCH_OR_SUBSTITUTE("TOUR:Abandon", L"ABANDON TOUR"));
		}
		else
		{
			GadgetButtonSetText(buttonAbandon, TheGameText->FETCH_OR_SUBSTITUTE("TOUR:NewTour", L"NEW TOUR"));
		}
	}
	for (Int k = 0; k < 2; k++)
	{
		if (buttonSpoil[k] == nullptr)
			continue;
		const Bool show = tourMode && tourHasSpoilsChoice();
		buttonSpoil[k]->winHide(!show);
		if (show)
			GadgetButtonSetText(buttonSpoil[k], tourSpoilButtonText(tourSpoilOffer(k)));
	}
	if (buttonReset)
	{
		buttonReset->winHide(!tourMode);
		GadgetButtonSetText(buttonReset, tourResetArmed
			? TheGameText->FETCH_OR_SUBSTITUTE("TOUR:ResetConfirm", L"RESET ALL?")
			: TheGameText->FETCH_OR_SUBSTITUTE("TOUR:Reset", L"RESET"));
	}
}

/// rebuild the whole menu for the current mode
static void refreshMenuMode()
{
	if (lastButtonIndex != -1)
	{
		isAutoSelecting = TRUE;
		GadgetCheckBoxSetChecked(buttonGeneralPosition[lastButtonIndex], FALSE);
		isAutoSelecting = FALSE;
		lastButtonIndex = -1;
	}

	if (tourMode)
	{
		tourSetupTargets();
		tourSetupRoster();
		tourShowBio(-1);
	}
	else
	{
		restoreSlotHomes();
		setEnabledButtons();
		updateCompletionState();
		tourSetupRoster();
		bioParent->winHide(TRUE);
		if (bioCompletedEntry)
			GadgetStaticTextSetText(bioCompletedEntry, UnicodeString::TheEmptyString);
	}
	tourUpdateModeButtons();
	tourUpdatePlayButton();
}

/// Play in tour mode: start the tour, or set up the battle. Returns TRUE if a game should start.
static Bool tourPreparePlay()
{
	const Int status = tourStatus();
	if (status == TOUR_STATUS_NONE)
	{
		if (tourPickedNation != TOUR_NATION_NONE)
		{
			tourStart(tourPickedNation, TheChallengeGenerals->getCurrentDifficulty());
			tourDeployed = -1;
			tourPickedNation = TOUR_NATION_NONE;
		}
		refreshMenuMode();
		return FALSE;
	}
	if (status != TOUR_STATUS_ACTIVE || lastButtonIndex < 0)
		return FALSE;

	const Int target = slotTarget[lastButtonIndex];
	if (!tourIsTargetAvailable(target) || !tourIsOffered(target, tourDeployed))
		return FALSE;

	TheCampaignManager->setCampaign(tourCampaignName(target));
	if (TheCampaignManager->getCurrentCampaign() == nullptr || TheCampaignManager->getCurrentMap().isEmpty())
		return FALSE;	// the mod's Campaign.ini has no tour campaigns

	Int templateNum = ThePlayerTemplateStore->getTemplateNumByName(tourGeneral(tourDeployed).templateName);
	TheChallengeGenerals->setCurrentPlayerTemplateNum(templateNum);
	GameSlot slot;
	const PlayerTemplate *playerTemplate = ThePlayerTemplateStore->getNthPlayerTemplate(templateNum);
	slot.setState(SLOT_PLAYER, playerTemplate->getDisplayName());
	slot.setPlayerTemplate(templateNum);
	TheChallengeGameInfo->setSlot(0, slot);

	tourBeginBattle(target, tourDeployed);
	return TRUE;
}

static Int findRosterButton( Int controlID )
{
	for (Int r = 0; r < TOUR_ROSTER_SIZE; r++)
	{
		if (tourRoster[r] && controlID == tourRosterID[r])
			return r;
	}
	return -1;
}

//-------------------------------------------------------------------------------------------------
/** init the challenge mode menu */
//-------------------------------------------------------------------------------------------------
void ChallengeMenuInit( WindowLayout *layout, void *userData )
{
	if( !TheChallengeGameInfo )
		TheChallengeGameInfo = NEW SkirmishGameInfo;

	TheChallengeGameInfo->init();
	TheChallengeGameInfo->clearSlotList();
	TheChallengeGameInfo->reset();
	TheChallengeGameInfo->enterGame();


	TheShell->showShellMap(TRUE);

	// init window ids and pointers
	parentID = TheNameKeyGenerator->nameToKey( "ChallengeMenu.wnd:ParentChallengeMenu" );
	parentMenu = TheWindowManager->winGetWindowFromId( nullptr, parentID );
	buttonPlayID = TheNameKeyGenerator->nameToKey( "ChallengeMenu.wnd:ButtonPlay" );
	buttonPlay = TheWindowManager->winGetWindowFromId( parentMenu, buttonPlayID );
	buttonBackID = TheNameKeyGenerator->nameToKey( "ChallengeMenu.wnd:ButtonBack" );
	buttonBack = TheWindowManager->winGetWindowFromId( parentMenu, buttonBackID );
	bioPortraitID = TheNameKeyGenerator->nameToKey( "ChallengeMenu.wnd:BioPortrait" );
	bioPortrait = TheWindowManager->winGetWindowFromId( parentMenu, bioPortraitID );
	bioNameEntryID = TheNameKeyGenerator->nameToKey( "ChallengeMenu.wnd:BioNameEntry" );
	bioLine1Entry = TheWindowManager->winGetWindowFromId( parentMenu, bioNameEntryID ); // this window has been repurposed
	bioDOBEntryID = TheNameKeyGenerator->nameToKey( "ChallengeMenu.wnd:BioDOBEntry" );
	bioLine2Entry = TheWindowManager->winGetWindowFromId( parentMenu, bioDOBEntryID ); // this window has been repurposed
	bioBirthplaceEntryID = TheNameKeyGenerator->nameToKey( "ChallengeMenu.wnd:BioBirthplaceEntry" );
	bioLine3Entry = TheWindowManager->winGetWindowFromId( parentMenu, bioBirthplaceEntryID ); // this window has been repurposed
	bioStrategyEntryID = TheNameKeyGenerator->nameToKey( "ChallengeMenu.wnd:BioStrategyEntry" );
	bioLine4Entry = TheWindowManager->winGetWindowFromId( parentMenu, bioStrategyEntryID ); // this window has been repurposed
	backdropID = TheNameKeyGenerator->nameToKey( "ChallengeMenu.wnd:MainBackdrop" );
	backdrop = TheWindowManager->winGetWindowFromId( parentMenu, backdropID);
	bioParentID = TheNameKeyGenerator->nameToKey( "ChallengeMenu.wnd:GeneralsBioParent" );
	bioParent = TheWindowManager->winGetWindowFromId( parentMenu, bioParentID);

	AsciiString strButtonName;
	for (Int i = 0; i < NUM_GENERALS; i++)
	{
		strButtonName.format("ChallengeMenu.wnd:GeneralPosition%d", i);
		buttonGeneralPositionID[i] = TheNameKeyGenerator->nameToKey( strButtonName );
		buttonGeneralPosition[i] = TheWindowManager->winGetWindowFromId( parentMenu, buttonGeneralPositionID[i] );
		DEBUG_ASSERTCRASH(buttonGeneralPosition[i], ("Could not find the ButtonGeneralPosition[%d]",i ));

		// start all buttons hidden, then expose them later if there is a general for this spot
		buttonGeneralPosition[i]->winHide( TRUE );

		strButtonName.format("ChallengeMenu.wnd:GeneralCompleted%d", i);
		completedBadge[i] = TheWindowManager->winGetWindowFromId( parentMenu, TheNameKeyGenerator->nameToKey( strButtonName ) );
		if (completedBadge[i])
		{
			completedBadge[i]->winHide( TRUE );
			// keep the 5:4 chevron art undistorted on wide screens
			Int x, y, w, h;
			completedBadge[i]->winGetPosition( &x, &y );
			completedBadge[i]->winGetSize( &w, &h );
			const Int fitW = h * 5 / 4;
			if (fitW < w)
			{
				completedBadge[i]->winSetPosition( x + (w - fitW) / 2, y );
				completedBadge[i]->winSetSize( fitW, h );
			}
		}
	}

	buttonModeID = TheNameKeyGenerator->nameToKey( "ChallengeMenu.wnd:ButtonMode" );
	buttonMode = TheWindowManager->winGetWindowFromId( parentMenu, buttonModeID );
	buttonAbandonID = TheNameKeyGenerator->nameToKey( "ChallengeMenu.wnd:ButtonAbandon" );
	buttonAbandon = TheWindowManager->winGetWindowFromId( parentMenu, buttonAbandonID );
	buttonResetID = TheNameKeyGenerator->nameToKey( "ChallengeMenu.wnd:ButtonReset" );
	buttonReset = TheWindowManager->winGetWindowFromId( parentMenu, buttonResetID );
	for (Int k = 0; k < 2; k++)
	{
		strButtonName.format("ChallengeMenu.wnd:ButtonSpoil%d", k);
		buttonSpoilID[k] = TheNameKeyGenerator->nameToKey( strButtonName );
		buttonSpoil[k] = TheWindowManager->winGetWindowFromId( parentMenu, buttonSpoilID[k] );
	}
	for (Int r = 0; r < TOUR_ROSTER_SIZE; r++)
	{
		strButtonName.format("ChallengeMenu.wnd:TourRoster%d", r);
		tourRosterID[r] = TheNameKeyGenerator->nameToKey( strButtonName );
		tourRoster[r] = TheWindowManager->winGetWindowFromId( parentMenu, tourRosterID[r] );
		if (tourRoster[r])
		{
			// square and centred, like the map medallions
			Int x, y, w, h;
			tourRoster[r]->winGetPosition( &x, &y );
			tourRoster[r]->winGetSize( &w, &h );
			const Int side = (w < h) ? w : h;
			tourRoster[r]->winSetPosition( x + (w - side) / 2, y + (h - side) / 2 );
			tourRoster[r]->winSetSize( side, side );
		}
	}

	buttonSpeedID = TheNameKeyGenerator->nameToKey( "ChallengeMenu.wnd:ButtonSpeed" );
	buttonSpeed = TheWindowManager->winGetWindowFromId( parentMenu, buttonSpeedID );
	bioCompletedEntry = TheWindowManager->winGetWindowFromId( parentMenu, TheNameKeyGenerator->nameToKey( "ChallengeMenu.wnd:BioCompletedEntry" ) );
	{
		static const char *const labelNames[4] = { "ChallengeMenu.wnd:BioLabelOperation", "ChallengeMenu.wnd:BioLabelCommander",
			"ChallengeMenu.wnd:BioLabelRank", "ChallengeMenu.wnd:BioLabelStrategy" };
		for (Int k = 0; k < 4; k++)
			bioLabel[k] = TheWindowManager->winGetWindowFromId( parentMenu, TheNameKeyGenerator->nameToKey( labelNames[k] ) );
	}

	// set defaults
	bioParent->winHide(TRUE);
	buttonPlay->winHide(TRUE);
	isAutoSelecting = FALSE;
	buttonSequenceStep = 0;
	setEnabledButtons();
	saveSlotHomes();
	updateCompletionState();
	updateSpeedButtonText();

	// Nation Tour: a battle that never reached the score screen was left, which counts as lost
	if (tourHasPendingBattle())
		tourResolvePendingBattle(FALSE);
	tourAbandonArmed = FALSE;
	tourResetArmed = FALSE;
	tourPickedNation = TOUR_NATION_NONE;
	tourDeployed = -1;
	// tour-only menu when the .wnd has the roster; the optional mode button switches back to operations
	tourMode = tourRoster[0] != nullptr && (buttonMode == nullptr || tourStatus() != TOUR_STATUS_NONE);
	refreshMenuMode();

	// show menu
	layout->hide( FALSE );

	// set keyboard focus to main parent
	TheWindowManager->winSetFocus( parentMenu );
	justEntered = TRUE;
	initialGadgetDelay = 2;
	GameWindow *winGadgetParent = TheWindowManager->winGetWindowFromId(nullptr, TheNameKeyGenerator->nameToKey("ChallengeMenu.wnd:GadgetParent"));
	if(winGadgetParent)
		winGadgetParent->winHide(TRUE);
	isShuttingDown = FALSE;

	if(!wndVideoManager)
		wndVideoManager = NEW WindowVideoManager;
	wndVideoManager->init();

	lastSelectionSound = 0;
	lastPreviewSound = 0;
	hasPlayedIntroAudio = FALSE;

}


//-------------------------------------------------------------------------------------------------
/** update the challenge mode menu */
//-------------------------------------------------------------------------------------------------
void ChallengeMenuUpdate( WindowLayout *layout, void *userData )
{
	if(justEntered)
	{
		if(initialGadgetDelay == 1)
		{
			TheTransitionHandler->setGroup("ChallengeMenuFade");
//			TheTransitionHandler->setGroup("ChallengeButtonsIntro");


			initialGadgetDelay = 2;
			justEntered = FALSE;
		}
		else
			initialGadgetDelay--;
	}

//	if (TheTransitionHandler->isFinished())
//		updateButtonSequence( 1 );

	// delay the voice for N updates after the transition is done
	if (!hasPlayedIntroAudio && TheTransitionHandler->isFinished())
	{
		introAudioMagicNumber++;
		if (introAudioMagicNumber == 10)
		{
			// "Choose your general."
			AudioEventRTS event( "Taunts_GCAnnouncer01" );
			TheAudio->addAudioEvent( &event );
			hasPlayedIntroAudio = TRUE;
		}
	}

	updateBio( TELETYPE_SKIP );

	if(isShuttingDown && TheShell->isAnimFinished() && TheTransitionHandler->isFinished())
	{
		TheShell->shutdownComplete( layout );
	}

	if(wndVideoManager)
		wndVideoManager->update();
}


//-------------------------------------------------------------------------------------------------
/** shutdown the challenge mode menu */
//-------------------------------------------------------------------------------------------------
void ChallengeMenuShutdown( WindowLayout *layout, void *userData )
{
	delete wndVideoManager;
	wndVideoManager = nullptr;

	lastButtonIndex = -1;

	buttonSequenceStep = 0;

	Bool popImmediate = *(Bool *)userData;
	if( popImmediate )
	{
		layout->hide( TRUE );
		TheShell->shutdownComplete( layout );
		return;
	}

	TheTransitionHandler->reverse("ChallengeMenuFade");
	isShuttingDown = TRUE;

	delete TheChallengeGameInfo;
	TheChallengeGameInfo = nullptr;

	TheAudio->removeAudioEvent( lastSelectionSound );
	TheAudio->removeAudioEvent( lastPreviewSound );
	lastSelectionSound = 0;
	lastPreviewSound = 0;
	introAudioMagicNumber = 0;
}


//-------------------------------------------------------------------------------------------------
/** challenge mode menu input callback */
//-------------------------------------------------------------------------------------------------
WindowMsgHandledType ChallengeMenuInput( GameWindow *window, UnsignedInt msg, WindowMsgData mData1, WindowMsgData mData2 )
{
	switch( msg )
	{

		// --------------------------------------------------------------------------------------------
		case GWM_CHAR:
		{
			UnsignedByte key = mData1;
			UnsignedByte state = mData2;

			switch( key )
			{

				// ----------------------------------------------------------------------------------------
				case KEY_ESC:
				{

					//
					// send a simulated selected event to the parent window of the
					// back/exit button
					//
					if( BitIsSet( state, KEY_STATE_UP ) )
					{

						TheWindowManager->winSendSystemMsg( window, GBM_SELECTED, (WindowMsgData)buttonBack, buttonBackID );

					}

					// don't let key fall through anywhere else
					return MSG_HANDLED;

				}

			}

		}

	}

	return MSG_IGNORED;

}


//-------------------------------------------------------------------------------------------------
/** challenge mode menu window system callback */
//-------------------------------------------------------------------------------------------------
WindowMsgHandledType ChallengeMenuSystem( GameWindow *window, UnsignedInt msg, WindowMsgData mData1, WindowMsgData mData2 )
{
	switch( msg )
	{
		case GWM_CREATE: break;

		case GWM_DESTROY: break;

		case GWM_INPUT_FOCUS:
		{
			// if we're givin the opportunity to take the keyboard focus we must say we want it
			if( mData1 == TRUE )
				*(Bool *)mData2 = TRUE;

			return MSG_HANDLED;
		}

		case GBM_MOUSE_ENTERING:
		{
			// preview the bio for this position
			GameWindow *control = (GameWindow *)mData1;
			Int controlID = control->winGetWindowId();
			Int buttonIndex = findPositionButton(controlID);
			if( buttonIndex != -1 && buttonIndex != lastButtonIndex )
			{
				setGeneralBio(buttonIndex);

				// special sound for Harvard
				AudioEventRTS event( "GUILogoMouseOver" );
				TheAudio->addAudioEvent( &event );

				lastHilitedIndex = buttonIndex;
			}

			break;
		}

		case GBM_MOUSE_LEAVING:
		{
			// set the bio back to the selected one
			GameWindow *control = (GameWindow *)mData1;
			Int controlID = control->winGetWindowId();
			Int buttonIndex = findPositionButton(controlID);
			if( buttonIndex != -1 && buttonIndex != lastButtonIndex )
			{
				if (lastButtonIndex == -1)
				{
					// they're just browsing and haven't made a selection yet
					// @todo: make this a nice transition
//					bioParent->winHide(TRUE);
//					buttonPlay->winHide(TRUE);
				}

				setGeneralBio(lastButtonIndex);
			}
			break;
		}

		case GBM_SELECTED:
		{
			UnicodeString filename;
			GameWindow *control = (GameWindow *)mData1;
			Int controlID = control->winGetWindowId();

 			// we don't need to handle these
 			if ( isAutoSelecting )
 			{
 				isAutoSelecting = FALSE;
 				break;
 			}

			Int buttonIndex = findPositionButton(controlID);
			if( buttonIndex != -1)
			{
				// partial radio button behavior (I'm not using actual radio buttons
				// because it limits options on how the interface can work, which is a
				// bad thing when the design is constantly in flux.)
				// ...basically this just makes you have exactly one button selected
				// once the first choice has been made.
				if (lastButtonIndex != -1)
				{
					isAutoSelecting = TRUE;
					GameWindow *lastControl = TheWindowManager->winGetWindowFromId( nullptr, buttonGeneralPositionID[lastButtonIndex]);
					GadgetCheckBoxToggle(lastControl);
				}

				// play audio to indicate selection
				TheAudio->removeAudioEvent(lastSelectionSound);
				TheAudio->removeAudioEvent(lastPreviewSound);
				const GeneralPersona* generals = TheChallengeGenerals->getChallengeGenerals();
				const GeneralPersona* previewed = &generals[buttonIndex];
				if (tourMode)
					previewed = tourPersona(slotTarget[buttonIndex]);
				if (previewed)
				{
					AudioEventRTS event( previewed->getPreviewSound() );
					lastPreviewSound = TheAudio->addAudioEvent( &event );
				}

/*
				// play audio to indicate selection
				TheAudio->removeAudioEvent(lastSelectionSound);
				TheAudio->removeAudioEvent(lastPreviewSound);
				const GeneralPersona* generals = TheChallengeGenerals->getChallengeGenerals();
				AudioEventRTS event( generals[buttonIndex].getSelectionSound() );
				lastSelectionSound = TheAudio->addAudioEvent( &event );
*/

				lastButtonIndex = buttonIndex;

				if (tourMode)
				{
					if (tourStatus() == TOUR_STATUS_NONE && slotNation[buttonIndex] >= 0)
						tourPickedNation = slotNation[buttonIndex];
					tourSetupRoster();	// the draft: the generals offered against this target
					tourShowBio(buttonIndex);
					tourUpdatePlayButton();
				}
				else
					buttonPlay->winHide(FALSE);

				//@todo: outro transitions
			}
			else if( controlID == buttonPlayID )
 			{
				if( TheChallengeGameInfo == nullptr )
				{
					// If this is null, then we must be on the way back out of this menu.
					// Don't crash, just eat the button click message.
					return MSG_HANDLED;
				}

				if (tourMode)
				{
					if (!tourPreparePlay())
						return MSG_HANDLED;
				}
				else
					setGeneralCampaign(lastButtonIndex);
				TheWritableGlobalData->m_pendingFile = TheCampaignManager->getCurrentMap();
				TheChallengeGameInfo->setMap(TheCampaignManager->getCurrentMap());

				// turn off the last button so the screen will be pristine when the user returns
				isAutoSelecting = TRUE;
				GameWindow *lastControl = TheWindowManager->winGetWindowFromId( nullptr, buttonGeneralPositionID[lastButtonIndex]);
				GadgetCheckBoxSetChecked(lastControl, FALSE);
				lastButtonIndex = -1;
//				introAudioHasPlayed = FALSE;

				buttonSequenceStep = 0;

				if (TheGameLogic->isInGame())
					TheGameLogic->clearGameData();

				// If the campaign has been reset, so has the campaign difficulty.  Restore it, just in case.
				DEBUG_ASSERTCRASH(TheChallengeGenerals, ("TheChallengeGenerals are not initialized."));
				if (TheChallengeGenerals)
				{
	        TheCampaignManager->setGameDifficulty(TheChallengeGenerals->getCurrentDifficulty());
					TheScriptEngine->setGlobalDifficulty(TheChallengeGenerals->getCurrentDifficulty());
				}
				// Nation Tour: the difficulty is fixed when the tour starts
				if (tourMode)
				{
					TheCampaignManager->setGameDifficulty((GameDifficulty)tourDifficulty());
					TheScriptEngine->setGlobalDifficulty((GameDifficulty)tourDifficulty());
				}

				// put a request in the message stream for a new game
				GameMessage *msg = TheMessageStream->appendMessage( GameMessage::MSG_NEW_GAME );
				msg->appendIntegerArgument(GAME_SINGLE_PLAYER);
				msg->appendIntegerArgument(TheCampaignManager->getGameDifficulty());
				msg->appendIntegerArgument(TheCampaignManager->getRankPoints());


        // Added so that, even though a ChallengeGame is really a SkirmishGame in SinglePlayerGame's clothing,
        // GameEngine will still apply the default "FRAME CAP" as it does during "Solo Missions."
        // ChallengeOps: use the game speed chosen in the challenge menu.
        msg->appendIntegerArgument(getChallengeRenderFps());	// FPS limit

				InitRandom(0);
			}
			else if( buttonSpeed && controlID == buttonSpeedID )
			{
				cycleGameSpeed();
			}
			else if( buttonMode && controlID == buttonModeID )
			{
				tourMode = !tourMode;
				tourAbandonArmed = FALSE;
				tourPickedNation = TOUR_NATION_NONE;
				refreshMenuMode();
			}
			else if( buttonReset && controlID == buttonResetID )
			{
				// two clicks: tour state and every Spec Ops record
				if (!tourResetArmed)
				{
					tourResetArmed = TRUE;
					tourAbandonArmed = FALSE;
					tourUpdateModeButtons();
				}
				else
				{
					tourResetAllProgress();
					tourResetArmed = FALSE;
					tourAbandonArmed = FALSE;
					tourDeployed = -1;
					tourPickedNation = TOUR_NATION_NONE;
					refreshMenuMode();
				}
			}
			else if( buttonAbandon && controlID == buttonAbandonID )
			{
				tourResetArmed = FALSE;
				if (tourStatus() == TOUR_STATUS_ACTIVE && !tourAbandonArmed)
				{
					tourAbandonArmed = TRUE;
					tourUpdateModeButtons();
				}
				else
				{
					tourReset();
					tourAbandonArmed = FALSE;
					tourDeployed = -1;
					refreshMenuMode();
				}
			}
			else if( (buttonSpoil[0] && controlID == buttonSpoilID[0]) || (buttonSpoil[1] && controlID == buttonSpoilID[1]) )
			{
				// spoils of war: take this reward, then the next battle can be picked
				tourTakeSpoil(controlID == buttonSpoilID[0] ? 0 : 1);
				tourAbandonArmed = FALSE;
				tourResetArmed = FALSE;
				tourDeployed = -1;
				refreshMenuMode();
			}
			else if( findRosterButton(controlID) != -1 )
			{
				if (tourRosterUpdating)
					break;
				const Int r = findRosterButton(controlID);
				if (tourStatus() == TOUR_STATUS_NONE)
					tourPickedNation = r;
				else if (tourRosterUsable(tourRosterGeneral(tourNation(), r)))
					tourDeployed = tourRosterGeneral(tourNation(), r);
				tourSetupRoster();	// radio behaviour
				tourShowBio(lastButtonIndex);
				tourUpdatePlayButton();
			}
			else if( controlID == buttonBackID )
			{
				TheShell->pop();
			}
			break;
		}

		default: return MSG_IGNORED;
	}

	return MSG_HANDLED;
}
