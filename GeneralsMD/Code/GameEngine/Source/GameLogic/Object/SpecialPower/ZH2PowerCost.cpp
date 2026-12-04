// ZH2: paid special powers. See ZH2PowerCost.h.
#include "PreRTS.h"	// This must go first in EVERY cpp file in the GameEngine

#include "GameLogic/ZH2PowerCost.h"
#include "Common/FileSystem.h"
#include "Common/ZH2Mods.h"
#include "Common/INI.h"
#include "Common/Money.h"
#include "Common/Player.h"
#include "Common/PlayerList.h"
#include "Common/SpecialPower.h"
#include "GameClient/ControlBar.h"
#include "GameClient/Eva.h"
#include "GameClient/GameText.h"
#include "GameClient/InGameUI.h"
#include "GameLogic/GameLogic.h"
#include "GameLogic/Object.h"

#include <map>

namespace
{
	typedef std::map<UnsignedInt, UnsignedInt> CostMap;

	CostMap &costs()
	{
		static CostMap s_costs;
		return s_costs;
	}

	Int s_scriptDepth = 0;	// > 0 while a script action runs
	UnsignedInt s_lastRefusalFrame = 0xFFFFFFFF;

	// Script-fired powers are free unless the player is a skirmish AI (whose scripts are its brain).
	Bool isFreeScriptUse(const Player *player)
	{
		return s_scriptDepth > 0 && !const_cast<Player *>(player)->isSkirmishAIPlayer();
	}
}

//-------------------------------------------------------------------------------------------------
void zh2ParsePowerCost(INI *ini, void *instance, void * /*store*/, const void * /*userData*/)
{
	const SpecialPowerTemplate *power = (const SpecialPowerTemplate *)instance;
	costs()[power->getID()] = INI::scanUnsignedInt(ini->getNextToken());
}

//-------------------------------------------------------------------------------------------------
UnsignedInt zh2PowerCost(const SpecialPowerTemplate *power)
{
	if (power == nullptr)
		return 0;
	CostMap::const_iterator it = costs().find(power->getID());
	return it == costs().end() ? 0 : it->second;
}

//-------------------------------------------------------------------------------------------------
Bool zh2CanAffordSpecialPower(const Player *player, const SpecialPowerTemplate *power)
{
	UnsignedInt cost = zh2PowerCost(power);
	if (cost == 0 || player == nullptr)
		return TRUE;
	return player->getMoney()->countMoney() >= cost;
}

//-------------------------------------------------------------------------------------------------
Bool zh2PowerCostAllows(const Object *source, const SpecialPowerTemplate *power)
{
	const Player *player = source ? source->getControllingPlayer() : nullptr;
	if (player == nullptr || isFreeScriptUse(player) || zh2CanAffordSpecialPower(player, power))
		return TRUE;

	// Tell the player who tried (client feedback only, once per frame: a refused power may be checked twice).
	if (player == ThePlayerList->getLocalPlayer() && s_lastRefusalFrame != TheGameLogic->getFrame())
	{
		s_lastRefusalFrame = TheGameLogic->getFrame();
		TheEva->setShouldPlay(EVA_InsufficientFunds);
		TheInGameUI->message("GUI:ZH2NotEnoughMoneyForPower");
	}
	return FALSE;
}

//-------------------------------------------------------------------------------------------------
void zh2PayForSpecialPower(Object *source, const SpecialPowerTemplate *power)
{
	Player *player = source ? source->getControllingPlayer() : nullptr;
	UnsignedInt cost = zh2PowerCost(power);
	if (player == nullptr || cost == 0 || isFreeScriptUse(player))
		return;
	player->getMoney()->withdraw(cost);
	player->getScoreKeeper()->addMoneySpent(cost);
}

//-------------------------------------------------------------------------------------------------
ZH2ScriptPowerScope::ZH2ScriptPowerScope()
{
	++s_scriptDepth;
}

ZH2ScriptPowerScope::~ZH2ScriptPowerScope()
{
	--s_scriptDepth;
}

//-------------------------------------------------------------------------------------------------
const char *zh2SkirmishScriptsPath()
{
	static const char *ZH2_PATH = "Data\\Scripts\\ZH2SkirmishScripts.scb";
	static const char *LIBRARY_PATH = "Data\\Scripts\\SkirmishScripts.scb";
	// a mod with its own AI library (Shockwave): its teams and build orders are made for its units.
	// ZH2's library, made from the retail one, left such an AI sitting on money it couldn't spend.
	FileInfo info;
	if (zh2ModGetFileInfo(LIBRARY_PATH, &info))
		return LIBRARY_PATH;
	return TheFileSystem->doesFileExist(ZH2_PATH) ? ZH2_PATH : LIBRARY_PATH;
}

//-------------------------------------------------------------------------------------------------
void zh2AddSpecialPowerCostToTooltip(const CommandButton *button, const Player *player,
	UnsignedInt &costToBuild, UnicodeString &cost, UnicodeString &descrip)
{
	if (button == nullptr)
		return;
	switch (button->getCommandType())
	{
		case GUI_COMMAND_SPECIAL_POWER:
		case GUI_COMMAND_SPECIAL_POWER_FROM_SHORTCUT:
		case GUI_COMMAND_SPECIAL_POWER_CONSTRUCT:
		case GUI_COMMAND_SPECIAL_POWER_CONSTRUCT_FROM_SHORTCUT:
			break;
		default:
			return;
	}

	UnsignedInt price = zh2PowerCost(button->getSpecialPowerTemplate());
	if (price == 0)
		return;

	costToBuild = price;
	cost.format(TheGameText->fetch("TOOLTIP:Cost"), price);
	if (!zh2CanAffordSpecialPower(player, button->getSpecialPowerTemplate()))
	{
		descrip.concat(L"\n\n");
		descrip.concat(TheGameText->fetch("TOOLTIP:TooltipNotEnoughMoneyToBuild"));
	}
}
