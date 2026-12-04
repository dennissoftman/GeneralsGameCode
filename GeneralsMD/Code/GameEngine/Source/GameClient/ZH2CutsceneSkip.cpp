// FILE: ZH2CutsceneSkip.cpp //////////////////////////////////////////////////////////////////////
// ZH2: Space skips a scripted cutscene. See ZH2CutsceneSkip.h.
///////////////////////////////////////////////////////////////////////////////////////////////////

#include "PreRTS.h"	// This must go first in EVERY cpp file in the GameEngine

#include "GameClient/ZH2CutsceneSkip.h"

#include "Common/AudioAffect.h"
#include "Common/GameAudio.h"
#include "GameClient/Color.h"
#include "GameClient/Display.h"
#include "GameClient/DisplayString.h"
#include "GameClient/DisplayStringManager.h"
#include "GameClient/GameFont.h"
#include "GameClient/GameText.h"
#include "GameClient/GameWindowManager.h"
#include "GameClient/GlobalLanguage.h"
#include "GameClient/InGameUI.h"
#include "GameLogic/GameLogic.h"
#include "GameLogic/ScriptEngine.h"

namespace
{
	enum { FONT_SIZE = 12 };

	Bool s_skipping = FALSE;
	DisplayString *s_text = nullptr;
	Bool s_textIsSkipping = FALSE;
	GameFont *s_font = nullptr;

	/// a single-player game with a scripted cutscene playing
	Bool cutscenePlaying()
	{
		if (TheGameLogic == nullptr || TheScriptEngine == nullptr || TheInGameUI == nullptr)
			return FALSE;
		if (!TheGameLogic->isInGame() || TheGameLogic->isInShellGame() || TheGameLogic->isInMultiplayerGame()
			|| TheGameLogic->isInReplayGame())
			return FALSE;
		return TheScriptEngine->isLetterBoxActive() || !TheInGameUI->getInputEnabled();
	}

	void endSkip()
	{
		if (!s_skipping)
			return;
		s_skipping = FALSE;
		if (TheAudio)
		{
			TheAudio->stopAudio( AudioAffect_Speech );	// lines that started during the skip
			TheAudio->unmuteAudio( AudioManager::MuteAudioReason_ZH2CutsceneSkip );
		}
	}
}

//-------------------------------------------------------------------------------------------------
Bool zh2TryStartCutsceneSkip()
{
	if (s_skipping)
		return TRUE;
	if (!cutscenePlaying() || TheGameLogic->isGamePaused() || TheInGameUI->isQuitMenuVisible())
		return FALSE;
	s_skipping = TRUE;
	if (TheAudio)
		TheAudio->muteAudio( AudioManager::MuteAudioReason_ZH2CutsceneSkip );
	return TRUE;
}

Bool zh2CutsceneSkipping()
{
	return s_skipping;
}

void zh2UpdateCutsceneSkip()
{
	if (s_skipping && (!cutscenePlaying() || TheGameLogic->isGamePaused()))
		endSkip();
}

//-------------------------------------------------------------------------------------------------
void zh2DrawCutsceneSkipHint()
{
	if (!s_skipping && !cutscenePlaying())
		return;
	if (TheDisplay == nullptr || TheWindowManager == nullptr || TheDisplayStringManager == nullptr)
		return;
	if (TheGameLogic->isGamePaused() || TheInGameUI->isQuitMenuVisible())
		return;

	GameFont *font = TheWindowManager->winFindFont( "Tahoma", TheGlobalLanguageData->adjustFontSize( FONT_SIZE ), FALSE );
	if (s_text == nullptr)
	{
		s_text = TheDisplayStringManager->newDisplayString();
		s_textIsSkipping = !s_skipping;	// forces the text below
	}
	if (font != s_font)
	{
		s_font = font;
		s_text->setFont( font );
	}
	if (s_textIsSkipping != s_skipping)
	{
		s_textIsSkipping = s_skipping;
		s_text->setText( s_skipping
			? TheGameText->FETCH_OR_SUBSTITUTE( "GUI:ZH2CutsceneSkipping", L"Skipping..." )
			: TheGameText->FETCH_OR_SUBSTITUTE( "GUI:ZH2CutsceneSkipHint", L"Space: skip" ) );
	}

	Real scale = TheDisplay->getHeight() / 1080.0f;
	if (scale < 1.0f)
		scale = 1.0f;
	Int width = 0, height = 0;
	s_text->getSize( &width, &height );
	const Int margin = REAL_TO_INT( 16 * scale );
	const Int x = (Int)TheDisplay->getWidth() - width - margin;
	const Int y = (Int)TheDisplay->getHeight() - height - margin;
	s_text->draw( x, y, GameMakeColor( 255, 255, 255, s_skipping ? 255 : 170 ), GameMakeColor( 0, 0, 0, 255 ) );
}

void zh2FreeCutsceneSkip()
{
	endSkip();
	if (s_text != nullptr && TheDisplayStringManager != nullptr)
		TheDisplayStringManager->freeDisplayString( s_text );
	s_text = nullptr;
	s_font = nullptr;
}
