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

// FILE: ChallengeGenerals.h //////////////////////////////////////////////////////////////////////
// Author: Steve Copeland, 6/24/2003
// Desc:   This is a manager for data pertaining to the Generals' Challenge personas and related GUI.
///////////////////////////////////////////////////////////////////////////////////////////////////

#include "PreRTS.h"	// This must go first in EVERY cpp file in the GameEngine

#include "GameClient/ChallengeGenerals.h"

#include "Common/FramePacer.h"
#include "Common/GlobalData.h"
#include "Common/OptionPreferences.h"
#include "Common/PlayerTemplate.h"
#include "GameNetwork/GameInfo.h"	// ZH2: LAN game speed


ChallengeGenerals *TheChallengeGenerals = nullptr;

// ChallengeOps ///////////////////////////////////////////////////////////////////////////////////
const Int ChallengeSpeedPresetFps[CHALLENGE_SPEED_PRESET_COUNT] = { 30, 40, 45, 60 };	// 1.0x, 1.3x, 1.5x, 2.0x (36 = 1.2x until 2026-12-10)
static const char *const ChallengeSpeedKey = "ChallengeGameSpeedFPS";

AsciiString getChallengeCompletionKey( const AsciiString& campaignName, Int difficulty )
{
	AsciiString key;
	key.format("ChallengeComplete_%s_%d", campaignName.str(), difficulty);
	return key;
}

Bool zh2HumanSkirmishGeneral( const AsciiString& playerTemplateName )
{
	return playerTemplateName.compare("FactionBossGeneral") == 0;
}

static Int readGameSpeedFps( const char *key )
{
	OptionPreferences pref;
	Int fallback = TheGlobalData ? TheGlobalData->m_framesPerSecondLimit : LOGICFRAMES_PER_SECOND;
	Int fps = pref.getInt(key, fallback);
	if (fps < LOGICFRAMES_PER_SECOND || fps > 1000)
		fps = LOGICFRAMES_PER_SECOND;
	return zh2NearestSpeedPreset(fps);	// ZH2: a speed saved before the presets changed
}

Int zh2NearestSpeedPreset( Int fps )
{
	Int best = ChallengeSpeedPresetFps[0];
	for (Int i = 1; i < CHALLENGE_SPEED_PRESET_COUNT; ++i)
		if (abs(ChallengeSpeedPresetFps[i] - fps) < abs(best - fps))
			best = ChallengeSpeedPresetFps[i];
	return best;
}

static void writeGameSpeedFps( const char *key, Int fps )
{
	OptionPreferences pref;
	pref.setInt(key, fps);
	pref.write();
}

Int getChallengeGameSpeedFps()
{
	return readGameSpeedFps(ChallengeSpeedKey);
}

void setChallengeGameSpeedFps( Int fps )
{
	writeGameSpeedFps(ChallengeSpeedKey, fps);
}

// ZH2: story campaign speed, chosen in the campaign hub
static const char *const CampaignSpeedKey = "CampaignGameSpeedFPS";

Int getCampaignGameSpeedFps()
{
	return readGameSpeedFps(CampaignSpeedKey);
}

void setCampaignGameSpeedFps( Int fps )
{
	writeGameSpeedFps(CampaignSpeedKey, fps);
}

Int getDisplayRefreshRate()
{
	// the current mode of the primary display; 0 and 1 mean "hardware default"
	DEVMODEA mode;
	memset(&mode, 0, sizeof(mode));
	mode.dmSize = sizeof(mode);
	if (EnumDisplaySettingsA(nullptr, ENUM_CURRENT_SETTINGS, &mode) && mode.dmDisplayFrequency > 1)
		return (Int)mode.dmDisplayFrequency;
	return 60;
}

Int getChallengeRenderFps()
{
	const Int logicFps = getChallengeGameSpeedFps();
	const Int renderFps = getDisplayRefreshRate();
	return (renderFps > logicFps) ? renderFps : logicFps;	// the logic can't run faster than the renderer
}

static Bool s_challengeSpeedActive = FALSE;	// the render/logic split runs (any single player game)
enum SpeedOwner { SPEED_OWNER_GAME, SPEED_OWNER_CHALLENGE, SPEED_OWNER_CAMPAIGN };
static Int s_speedOwner = SPEED_OWNER_GAME;	// who chose the logic rate; a chosen speed wins over script frame caps
static Bool s_savedLogicTimeScaleEnabled = FALSE;
static Int s_savedLogicTimeScaleFps = 0;
static Int s_requestedGameFps = 0;

/// logic at logicFps, render at the display refresh rate (never slower than the logic)
static void beginGameSpeedSplit( Int logicFps, Int owner )
{
	if (logicFps < 1 || logicFps > 1000)
		logicFps = TheGlobalData->m_framesPerSecondLimit;
	if (!s_challengeSpeedActive)
	{
		s_savedLogicTimeScaleEnabled = TheFramePacer->isLogicTimeScaleEnabled();
		s_savedLogicTimeScaleFps = TheFramePacer->getLogicTimeScaleFps();
		s_challengeSpeedActive = TRUE;
	}
	s_speedOwner = owner;
	const Int refresh = getDisplayRefreshRate();
	TheFramePacer->setFramesPerSecondLimit(refresh > logicFps ? refresh : logicFps);
	TheWritableGlobalData->m_useFpsLimit = TRUE;
	TheFramePacer->setLogicTimeScaleFps(logicFps);
	TheFramePacer->enableLogicTimeScale(TRUE);
}

void beginChallengeGameSpeed()
{
	beginGameSpeedSplit(getChallengeGameSpeedFps(), SPEED_OWNER_CHALLENGE);
}

void setRequestedGameFps( Int fps )
{
	s_requestedGameFps = fps;
}

void beginSinglePlayerGameSpeed( Bool challenge, Bool storyCampaign )
{
	if (challenge)
		beginChallengeGameSpeed();
	else if (storyCampaign)
		beginGameSpeedSplit(getCampaignGameSpeedFps(), SPEED_OWNER_CAMPAIGN);
	else
		beginGameSpeedSplit(s_requestedGameFps > 0 ? s_requestedGameFps : TheGlobalData->m_framesPerSecondLimit, SPEED_OWNER_GAME);
}

void scriptSetGameSpeedFps( Int fps )
{
	// a speed the player chose owns the logic rate
	if (s_speedOwner == SPEED_OWNER_CHALLENGE)
		beginChallengeGameSpeed();
	else if (s_speedOwner == SPEED_OWNER_CAMPAIGN)
		beginGameSpeedSplit(getCampaignGameSpeedFps(), SPEED_OWNER_CAMPAIGN);
	else
		beginGameSpeedSplit(fps > 0 ? fps : TheGlobalData->m_framesPerSecondLimit, SPEED_OWNER_GAME);
}

void beginNetworkGameRender()
{
	// ZH2: retail turned the frame cap off for network games, because render and logic ran in step and the
	// network set the pace. Upstream split them, so LAN games then drew as fast as the GPU could (700+ FPS).
	// Draw at the display refresh rate instead; the network still sets the logic rate (never above
	// the game speed the host picked), and drawing never runs slower than it.
	const Int logicMax = zh2GameSpeedFps(TheGameInfo);
	const Int refresh = getDisplayRefreshRate();
	TheFramePacer->setFramesPerSecondLimit(refresh > logicMax ? refresh : logicMax);
	TheWritableGlobalData->m_useFpsLimit = TRUE;
}

void beginReplayGameSpeed()
{
	// a replay of a LAN game the host sped up or slowed down plays at that speed. Replays step the logic
	// with the drawing (retail), so the frame cap is the speed; the speed keys still change it.
	if (TheGameInfo == nullptr || TheGameInfo->getZH2GameSpeed() <= 0)
		return;
	TheFramePacer->setFramesPerSecondLimit(TheGameInfo->getZH2GameSpeed());
	TheWritableGlobalData->m_useFpsLimit = TRUE;
}

void endChallengeGameSpeed()
{
	if (!s_challengeSpeedActive)
		return;
	s_challengeSpeedActive = FALSE;
	TheFramePacer->setLogicTimeScaleFps(s_savedLogicTimeScaleFps);
	TheFramePacer->enableLogicTimeScale(s_savedLogicTimeScaleEnabled);
}

Bool isChallengeGameSpeedActive()
{
	return s_challengeSpeedActive;
}

ChallengeGenerals *createChallengeGenerals()
{
	return MSGNEW("ChallengeGenerals") ChallengeGenerals;
}


ChallengeGenerals::ChallengeGenerals()
{
	//ctor
}


ChallengeGenerals::~ChallengeGenerals()
{
	//dtor
}


void ChallengeGenerals::init()
{
	INI ini;
	ini.loadFileDirectory( "Data\\INI\\ChallengeMode", INI_LOAD_OVERWRITE, nullptr );
}


void ChallengeGenerals::parseGeneralPersona(INI *ini, void *instance, void *store, const void *userData)
{
	static const FieldParse dataFieldParse[] =
	{
		{ "StartsEnabled",			INI::parseBool, nullptr, offsetof( GeneralPersona, m_bStartsEnabled ) },
		{ "BioNameString",			INI::parseAsciiString, nullptr, offsetof( GeneralPersona, m_strBioName ) },
		{ "BioDOBString",			INI::parseAsciiString, nullptr, offsetof( GeneralPersona, m_strBioDOB ) },
		{ "BioBirthplaceString",	INI::parseAsciiString, nullptr, offsetof( GeneralPersona, m_strBioBirthplace ) },
		{ "BioStrategyString",		INI::parseAsciiString, nullptr, offsetof( GeneralPersona, m_strBioStrategy ) },
		{ "BioRankString",			INI::parseAsciiString, nullptr, offsetof( GeneralPersona, m_strBioRank ) },
		{ "BioBranchString",		INI::parseAsciiString, nullptr, offsetof( GeneralPersona, m_strBioBranch ) },
		{ "BioClassNumberString",	INI::parseAsciiString, nullptr, offsetof( GeneralPersona, m_strBioClassNumber ) },
		{ "BioPortraitSmall",		INI::parseMappedImage, nullptr, offsetof( GeneralPersona, m_imageBioPortraitSmall ) },
		{ "BioPortraitLarge",		INI::parseMappedImage, nullptr, offsetof( GeneralPersona, m_imageBioPortraitLarge ) },
		{ "Campaign",				INI::parseAsciiString, nullptr, offsetof( GeneralPersona, m_strCampaign ) },
		{ "PlayerTemplate",			INI::parseAsciiString, nullptr, offsetof( GeneralPersona, m_strPlayerTemplateName ) },
		{ "PortraitMovieLeftName",		INI::parseAsciiString, nullptr, offsetof( GeneralPersona, m_strPortraitMovieLeftName ) },
		{ "PortraitMovieRightName",		INI::parseAsciiString, nullptr, offsetof( GeneralPersona, m_strPortraitMovieRightName ) },
		{ "DefeatedImage",			INI::parseMappedImage, nullptr, offsetof( GeneralPersona, m_imageDefeated ) },
		{ "VictoriousImage",		INI::parseMappedImage, nullptr, offsetof( GeneralPersona, m_imageVictorious ) },
		{ "DefeatedString",			INI::parseAsciiString, nullptr, offsetof( GeneralPersona, m_strDefeated ) },
		{ "VictoriousString",		INI::parseAsciiString, nullptr, offsetof( GeneralPersona, m_strVictorious ) },
		{ "SelectionSound",			INI::parseAsciiString, nullptr, offsetof( GeneralPersona, m_strSelectionSound ) },
		{ "TauntSound1",				INI::parseAsciiString, nullptr, offsetof( GeneralPersona, m_strTauntSound1 ) },
		{ "TauntSound2",				INI::parseAsciiString, nullptr, offsetof( GeneralPersona, m_strTauntSound2 ) },
		{ "TauntSound3",				INI::parseAsciiString, nullptr, offsetof( GeneralPersona, m_strTauntSound3 ) },
		{ "WinSound",						INI::parseAsciiString, nullptr, offsetof( GeneralPersona, m_strWinSound ) },
		{ "LossSound",					INI::parseAsciiString, nullptr, offsetof( GeneralPersona, m_strLossSound ) },
		{ "PreviewSound",					INI::parseAsciiString, nullptr, offsetof( GeneralPersona, m_strPreviewSound ) },
		{ "NameSound",					INI::parseAsciiString, nullptr, offsetof( GeneralPersona, m_strNameSound ) },

		{ nullptr, nullptr, nullptr, 0 }
	};
	ini->initFromINI(store, dataFieldParse);
}


const FieldParse ChallengeGenerals::s_fieldParseTable[] =
{
	{ "GeneralPersona0", ChallengeGenerals::parseGeneralPersona, nullptr, offsetof( ChallengeGenerals, m_position[0] ) },
	{ "GeneralPersona1", ChallengeGenerals::parseGeneralPersona, nullptr, offsetof( ChallengeGenerals, m_position[1] ) },
	{ "GeneralPersona2", ChallengeGenerals::parseGeneralPersona, nullptr, offsetof( ChallengeGenerals, m_position[2] ) },
	{ "GeneralPersona3", ChallengeGenerals::parseGeneralPersona, nullptr, offsetof( ChallengeGenerals, m_position[3] ) },
	{ "GeneralPersona4", ChallengeGenerals::parseGeneralPersona, nullptr, offsetof( ChallengeGenerals, m_position[4] ) },
	{ "GeneralPersona5", ChallengeGenerals::parseGeneralPersona, nullptr, offsetof( ChallengeGenerals, m_position[5] ) },
	{ "GeneralPersona6", ChallengeGenerals::parseGeneralPersona, nullptr, offsetof( ChallengeGenerals, m_position[6] ) },
	{ "GeneralPersona7", ChallengeGenerals::parseGeneralPersona, nullptr, offsetof( ChallengeGenerals, m_position[7] ) },
	{ "GeneralPersona8", ChallengeGenerals::parseGeneralPersona, nullptr, offsetof( ChallengeGenerals, m_position[8] ) },
	{ "GeneralPersona9", ChallengeGenerals::parseGeneralPersona, nullptr, offsetof( ChallengeGenerals, m_position[9] ) },
	{ "GeneralPersona10", ChallengeGenerals::parseGeneralPersona, nullptr, offsetof( ChallengeGenerals, m_position[10] ) },
	{ "GeneralPersona11", ChallengeGenerals::parseGeneralPersona, nullptr, offsetof( ChallengeGenerals, m_position[11] ) },
	{ nullptr, nullptr, nullptr, 0 }
};


//-------------------------------------------------------------------------------------------------
/** Parse Gen Challenge entries */
//-------------------------------------------------------------------------------------------------
void INI::parseChallengeModeDefinition( INI* ini )
{
	if( TheChallengeGenerals )
	{
		ini->initFromINI( TheChallengeGenerals, TheChallengeGenerals->getFieldParse() );
	}
}

const GeneralPersona* ChallengeGenerals::getPlayerGeneralByCampaignName( AsciiString name ) const
{
	for (Int i = 0; i < NUM_GENERALS; i++)
	{
		AsciiString campaignName = m_position[i].getCampaign();
		if (campaignName.compareNoCase( name.str() ) == 0)
			return &m_position[i];
	}

	// ChallengeOps: Nation Tour battles are not tied to a persona, the player general is the deployed one
	const PlayerTemplate *playerTemplate = ThePlayerTemplateStore->getNthPlayerTemplate( m_PlayerTemplateNum );
	if (playerTemplate)
	{
		const GeneralPersona *persona = getGeneralByTemplateName( playerTemplate->getName() );
		if (persona)
			return persona;
	}

	DEBUG_CRASH(("Can't find General by Campaign Name"));
	return nullptr;
}

const GeneralPersona* ChallengeGenerals::getGeneralByGeneralName( AsciiString name ) const
{
	for (Int i = 0; i < NUM_GENERALS; i++)
	{
		AsciiString generalName = m_position[i].getBioName();
		if (generalName.compareNoCase( name.str() ) == 0)
			return &m_position[i];
	}
	return nullptr;
}

const GeneralPersona* ChallengeGenerals::getGeneralByTemplateName( AsciiString name ) const
{
	for (Int i = 0; i < NUM_GENERALS; i++)
	{
		AsciiString templateName = m_position[i].getPlayerTemplateName();
		if (templateName.compareNoCase( name.str() ) == 0)
			return &m_position[i];
	}
	return nullptr;
}
