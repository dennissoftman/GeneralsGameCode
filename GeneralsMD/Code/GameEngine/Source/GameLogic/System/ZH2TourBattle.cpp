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
// FILE: ZH2TourBattle.cpp ////////////////////////////////////////////////////////////////////////
// ZH2 Nation Tour battles: spoils and enemy traits. See ZH2TourBattle.h.
///////////////////////////////////////////////////////////////////////////////////////////////////

#include "PreRTS.h"	// This must go first in EVERY cpp file in the GameEngine
#include "GameLogic/ZH2TourBattle.h"

#include <set>

#include "Common/Player.h"
#include "Common/PlayerList.h"
#include "Common/Team.h"
#include "GameClient/CampaignManager.h"
#include "GameClient/ChallengeTour.h"
#include "GameLogic/ExperienceTracker.h"
#include "GameLogic/GameLogic.h"
#include "GameLogic/Object.h"
#include "GameLogic/Module/BodyModule.h"

namespace
{
	const Real FORTIFIED_HEALTH = 1.5f;		///< structures
	const Real HARDENED_HEALTH = 1.25f;		///< units
	const UnsignedInt CHECK_FRAMES = LOGICFRAMES_PER_SECOND / 2;

	Bool s_checked = FALSE;		///< the battle was looked at (1 s in)
	Bool s_active = FALSE;		///< a tour battle with enemy traits
	UnsignedInt s_traits = 0;	///< 1 << TourTrait
	std::set<ObjectID> s_done;	///< enemy objects that have their traits

	Bool hasTrait( Int trait )
	{
		return (s_traits & (1u << trait)) != 0;
	}

	Bool isTourBattle()
	{
		if (!TheGameLogic->isInSinglePlayerGame() || TheCampaignManager == nullptr)
			return FALSE;
		Campaign *campaign = TheCampaignManager->getCurrentCampaign();
		return campaign != nullptr && isTourCampaignName(campaign->m_name) && tourHasPendingBattle();
	}

	/// computer players at war with the local player (not the civilians)
	Bool isEnemyPlayer( Player *player, Player *local )
	{
		return player != nullptr && player != local && player->getPlayerType() == PLAYER_COMPUTER
			&& player->getDefaultTeam() != nullptr && local->getRelationship(player->getDefaultTeam()) == ENEMIES;
	}

	void makeVeteran( Object *obj )
	{
		ExperienceTracker *xp = obj->getExperienceTracker();
		if (xp && xp->isTrainable() && xp->getVeterancyLevel() < LEVEL_VETERAN)
			xp->setVeterancyLevel(LEVEL_VETERAN, FALSE);
	}

	void scaleMaxHealth( Object *obj, Real scale )
	{
		BodyModuleInterface *body = obj->getBodyModule();
		if (body && body->getMaxHealth() > 0.0f)
			body->setMaxHealth(body->getMaxHealth() * scale, PRESERVE_RATIO);
	}

	/// the player's starting units become Veterans (spoils)
	void playerUnitVeteran( Object *obj, void * )
	{
		if (!obj->isKindOf(KINDOF_STRUCTURE) && !obj->isEffectivelyDead())
			makeVeteran(obj);
	}

	struct EnemyPass
	{
		Bool boost;	///< FALSE: only mark as done (a loaded save)
	};

	/// an enemy object gets its traits, once
	void enemyObject( Object *obj, void *userData )
	{
		if (obj->isEffectivelyDead() || s_done.count(obj->getID()))
			return;
		const Bool structure = obj->isKindOf(KINDOF_STRUCTURE);
		if (!structure && obj->getAI() == nullptr)
			return;	// not a unit (projectiles, mines, ...)
		s_done.insert(obj->getID());
		if (!((const EnemyPass *)userData)->boost)
			return;
		if (structure)
		{
			if (hasTrait(TOUR_TRAIT_FORTIFIED))
				scaleMaxHealth(obj, FORTIFIED_HEALTH);
		}
		else
		{
			if (hasTrait(TOUR_TRAIT_HARDENED))
				scaleMaxHealth(obj, HARDENED_HEALTH);
			if (hasTrait(TOUR_TRAIT_VETERANS))
				makeVeteran(obj);
		}
	}

	void passEnemies( Player *local, Bool boost )
	{
		EnemyPass pass;
		pass.boost = boost;
		for (Int i = 0; i < ThePlayerList->getPlayerCount(); i++)
		{
			Player *player = ThePlayerList->getNthPlayer(i);
			if (isEnemyPlayer(player, local))
				player->iterateObjects(enemyObject, &pass);
		}
	}
}

// ------------------------------------------------------------------------------------------------
void zh2ResetTourBattle()
{
	s_checked = FALSE;
	s_active = FALSE;
	s_traits = 0;
	s_done.clear();
}

// ------------------------------------------------------------------------------------------------
void zh2UpdateTourBattle()
{
	const UnsignedInt frame = TheGameLogic->getFrame();
	if (frame < LOGICFRAMES_PER_SECOND)
		return;
	Player *local = ThePlayerList->getLocalPlayer();
	if (local == nullptr)
		return;

	if (!s_checked)
	{
		s_checked = TRUE;
		if (!isTourBattle())
			return;
		// a save loaded later than 1 s in already has everything
		const Bool fresh = frame == LOGICFRAMES_PER_SECOND;
		s_traits = tourBattleEnemyTraits();
		s_active = s_traits != 0;

		if (fresh)
		{
			Int money = 0, points = 0;
			Bool veterans = FALSE;
			if (tourBattleSpoils(&money, &points, &veterans))
			{
				if (money > 0)
					local->getMoney()->deposit(money, FALSE, FALSE);
				if (points > 0)
					local->addSciencePurchasePoints(points);
				if (veterans)
					local->iterateObjects(playerUnitVeteran, nullptr);
			}
			if (hasTrait(TOUR_TRAIT_WARCHEST))
			{
				for (Int i = 0; i < ThePlayerList->getPlayerCount(); i++)
				{
					Player *player = ThePlayerList->getNthPlayer(i);
					if (isEnemyPlayer(player, local))
						player->getMoney()->deposit(TOUR_TRAIT_WARCHEST_MONEY, FALSE, FALSE);
				}
			}
		}
		if (s_active)
			passEnemies(local, fresh);
		return;
	}

	if (s_active && frame % CHECK_FRAMES == 0)
		passEnemies(local, TRUE);
}
