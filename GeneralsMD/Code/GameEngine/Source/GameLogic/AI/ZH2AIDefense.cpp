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

// ZH2AIDefense.cpp: see ZH2AIDefense.h

#include "PreRTS.h"	// This must go first in EVERY cpp file in the GameEngine
#include "GameLogic/ZH2AIDefense.h"

#include "Common/BuildAssistant.h"
#include "Common/Player.h"
#include "Common/PlayerList.h"
#include "Common/ThingFactory.h"
#include "Common/ThingTemplate.h"
#include "GameClient/TerrainVisual.h"
#include "GameLogic/AIPathfind.h"
#include "GameLogic/AIPlayer.h"
#include "GameLogic/Damage.h"
#include "GameLogic/GameLogic.h"
#include "GameLogic/Object.h"
#include "GameLogic/SidesList.h"
#include "GameLogic/Module/BodyModule.h"

namespace
{
	enum { DIRS = 16 };												///< 22.5 degree sectors around the base centre
	const Real SECTOR = 2 * PI / DIRS;
	const Real DECAY = 0.99616f;							///< per second: half-life 3 minutes
	const Real MIN_THREAT = 3.0f;							///< structure-seconds of damage before it counts
	const Real THREAT_WEIGHT = 3.0f;					///< the most attacked sector vs. the scripts' wish (1)

	Real s_threat[MAX_PLAYER_COUNT][DIRS];

	Int sectorOf( Real dx, Real dy )
	{
		Real a = WWMath::Atan2( dy, dx );
		if (a < 0)
			a += 2 * PI;
		Int s = (Int)(a / SECTOR + 0.5f);
		return s % DIRS;
	}

	Real sectorAngle( Int s ) { return s * SECTOR; }

	/// 1 toward `dir`, 0 at 90 degrees or more
	Real wish( Int s, Real dir )
	{
		const Real c = WWMath::Cos( sectorAngle( s ) - dir );
		return c > 0 ? c * c : 0;
	}

	Bool isDefense( const ThingTemplate *t )
	{
		return t != nullptr && t->isKindOf( KINDOF_FS_BASE_DEFENSE );
	}

	/// defenses (built, being built or requested) per sector
	void coverage( Player *player, const Coord3D& center, Real maxDist, Real cover[DIRS] )
	{
		for (Int s = 0; s < DIRS; ++s)
			cover[s] = 0;
		const Real maxSqr = maxDist * maxDist;
		for (Object *o = TheGameLogic->getFirstObject(); o; o = o->getNextObject())
		{
			if (o->getControllingPlayer() != player || o->isEffectivelyDead() || !isDefense( o->getTemplate() ))
				continue;
			const Real dx = o->getPosition()->x - center.x, dy = o->getPosition()->y - center.y;
			if (dx * dx + dy * dy > maxSqr)
				continue;
			const Int s = sectorOf( dx, dy );
			cover[s] += 1;
			cover[(s + 1) % DIRS] += 0.5f;
			cover[(s + DIRS - 1) % DIRS] += 0.5f;
		}
		for (BuildListInfo *info = player->getBuildList(); info; info = info->getNext())
		{
			if (!info->isPriorityBuild() || info->getObjectID() != INVALID_ID)
				continue;
			if (!isDefense( TheThingFactory->findTemplate( info->getTemplateName() ) ))
				continue;
			const Real dx = info->getLocation()->x - center.x, dy = info->getLocation()->y - center.y;
			const Int s = sectorOf( dx, dy );
			cover[s] += 1;
			cover[(s + 1) % DIRS] += 0.5f;
			cover[(s + DIRS - 1) % DIRS] += 0.5f;
		}
	}

	/// not on top of a requested, not yet started building
	Bool clearOfPlans( Player *player, const Coord3D& pos, Real radius )
	{
		for (BuildListInfo *info = player->getBuildList(); info; info = info->getNext())
		{
			if (info->getObjectID() != INVALID_ID)
				continue;
			const ThingTemplate *t = TheThingFactory->findTemplate( info->getTemplateName() );
			if (t == nullptr)
				continue;
			const Real r = radius + t->getTemplateGeometryInfo().getBoundingCircleRadius();
			const Real dx = info->getLocation()->x - pos.x, dy = info->getLocation()->y - pos.y;
			if (dx * dx + dy * dy < r * r)
				return FALSE;
		}
		return TRUE;
	}

	Bool s_abRead = FALSE;
	AsciiString s_abOff;
}

//-------------------------------------------------------------------------------------------------
Bool zh2AIAdaptiveDefense( const Player *constPlayer )
{
	Player *player = const_cast<Player *>( constPlayer );	// isSkirmishAIPlayer isn't const
	if (player == nullptr || !player->isSkirmishAIPlayer() || TheGameLogic->getGameMode() == GAME_SINGLE_PLAYER)
		return FALSE;
	if (!s_abRead)
	{
		s_abRead = TRUE;
		const char *ab = getenv( "ZH2_AB_NO_DEFENSE" );
		s_abOff = ab ? ab : "";
	}
	if (s_abOff.isEmpty())
		return TRUE;
	const Int slot = ThePlayerList->getSlotIndex( player->getPlayerIndex() );
	return !(slot >= 0 && slot <= 9 && strchr( s_abOff.str(), '0' + slot ) != nullptr);
}

//-------------------------------------------------------------------------------------------------
void zh2UpdateAIDefenseThreat( AIPlayer *ai, Player *player )
{
	const Int idx = player->getPlayerIndex();
	if (idx < 0 || idx >= MAX_PLAYER_COUNT)
		return;
	const UnsignedInt now = TheGameLogic->getFrame();
	if ((now + idx) % LOGICFRAMES_PER_SECOND != 0)
		return;
	if (!zh2AIAdaptiveDefense( player ))
		return;
	Coord3D center;
	if (!ai->getBaseCenter( &center ))
		return;
	for (Int s = 0; s < DIRS; ++s)
		s_threat[idx][s] *= DECAY;

	// structures in and around the base, hit by an enemy in the last second
	const Real reach = ai->getBaseRadius() * 1.6f + 100.0f;
	const Real reachSqr = reach * reach;
	for (Object *o = TheGameLogic->getFirstObject(); o; o = o->getNextObject())
	{
		if (o->getControllingPlayer() != player || !o->isKindOf( KINDOF_STRUCTURE ) || o->isEffectivelyDead())
			continue;
		const Real vx = o->getPosition()->x - center.x, vy = o->getPosition()->y - center.y;
		if (vx * vx + vy * vy > reachSqr)
			continue;
		BodyModuleInterface *body = o->getBodyModule();
		if (body == nullptr)
			continue;
		const UnsignedInt *stamp = body->getLastDamageTimestamp();
		const DamageInfo *dmg = body->getLastDamageInfo();
		if (stamp == nullptr || dmg == nullptr || *stamp + LOGICFRAMES_PER_SECOND <= now)
			continue;
		if (dmg->in.m_damageType == DAMAGE_HEALING || dmg->in.m_sourceID == INVALID_ID)
			continue;
		const Object *src = TheGameLogic->findObjectByID( dmg->in.m_sourceID );
		if (src == nullptr || player->getRelationship( src->getTeam() ) != ENEMIES)
			continue;
		// from where the attacker is (aircraft and artillery included); the victim if it's on top of the centre
		Real dx = src->getPosition()->x - center.x, dy = src->getPosition()->y - center.y;
		if (dx * dx + dy * dy < 1.0f)
		{
			dx = vx;
			dy = vy;
		}
		s_threat[idx][sectorOf( dx, dy )] += 1.0f;
	}
}

//-------------------------------------------------------------------------------------------------
Bool zh2PlaceAIDefense( AIPlayer *ai, Player *player, const ThingTemplate *defense, Bool flank,
	const Coord3D *front, const Coord3D *flanks, Int flankCount, Real ring, Coord3D *pos, Real *angle )
{
	Coord3D center;
	if (!ai->getBaseCenter( &center ) || defense == nullptr)
		return FALSE;
	const Int idx = player->getPlayerIndex();
	const Real *threat = s_threat[idx];

	Real maxThreat = 0;
	Real smooth[DIRS];
	for (Int s = 0; s < DIRS; ++s)
		smooth[s] = threat[s] + 0.5f * (threat[(s + 1) % DIRS] + threat[(s + DIRS - 1) % DIRS]);
	for (Int s = 0; s < DIRS; ++s)
		if (smooth[s] > maxThreat)
			maxThreat = smooth[s];

	Real cover[DIRS];
	coverage( player, center, ring * 2 + 100.0f, cover );

	const Real frontDir = WWMath::Atan2( front->y - center.y, front->x - center.x );
	Real score[DIRS];
	for (Int s = 0; s < DIRS; ++s)
	{
		Real w = 0;
		if (flank)
		{
			for (Int f = 0; f < flankCount; ++f)
			{
				const Real w2 = wish( s, WWMath::Atan2( flanks[f].y - center.y, flanks[f].x - center.x ) );
				if (w2 > w)
					w = w2;
			}
		}
		else
			w = wish( s, frontDir );
		if (maxThreat >= MIN_THREAT)
			w += THREAT_WEIGHT * smooth[s] / maxThreat;
		score[s] = w / (1 + cover[s]);
	}

	const Real radius = defense->getTemplateGeometryInfo().getBoundingCircleRadius();
	Bool tried[DIRS] = { FALSE };
	for (Int pick = 0; pick < 5; ++pick)
	{
		Int best = -1;
		for (Int s = 0; s < DIRS; ++s)
			if (!tried[s] && score[s] > 0 && (best < 0 || score[s] > score[best]))
				best = s;
		if (best < 0)
			return FALSE;
		tried[best] = TRUE;

		// around the sector's middle: along the ring within the sector, then a little out and in
		static const Real radial[] = { 0, 2, 4, -2, 6, 8 };
		static const Real along[] = { 0, 0.25f, -0.25f, 0.5f, -0.5f };
		for (Int r = 0; r < (Int)(sizeof( radial ) / sizeof( radial[0] )); ++r)
		{
			const Real dist = ring + radial[r] * PATHFIND_CELL_SIZE_F;
			for (Int a = 0; a < (Int)(sizeof( along ) / sizeof( along[0] )); ++a)
			{
				const Real dir = sectorAngle( best ) + along[a] * SECTOR;
				Coord3D p = center;
				p.x += dist * WWMath::Cos( dir );
				p.y += dist * WWMath::Sin( dir );
				if (!clearOfPlans( player, p, radius ))
					continue;
				const Bool ok = TheBuildAssistant->isLocationLegalToBuild( &p, defense, dir,
					BuildAssistant::TERRAIN_RESTRICTIONS | BuildAssistant::NO_OBJECT_OVERLAP | BuildAssistant::CLEAR_PATH,
					nullptr, player ) == LBC_OK;
				TheTerrainVisual->removeAllBibs();	// isLocationLegalToBuild adds bib feedback
				if (!ok)
					continue;
				p.z = 0;	// build list locations are ground relative
				if (const char *log = getenv( "ZH2_BUILD_LOG" ))
				{
					if (*log)
					{
						if (FILE *f = fopen( log, "a" ))
						{
							Int top = 0;
							for (Int s = 1; s < DIRS; ++s)
								if (smooth[s] > smooth[top])
									top = s;
							fprintf( f, "%u\t%d\tdefense-pick\tsector %d\tthreat %.0f (most %.0f at sector %d)\tcover %.1f\tfront sector %d\n",
								TheGameLogic->getFrame(), idx, best, smooth[best], smooth[top], top, cover[best],
								sectorOf( front->x - center.x, front->y - center.y ) );
							fclose( f );
						}
					}
				}
				*pos = p;
				*angle = dir;	// facing out
				return TRUE;
			}
		}
	}
	return FALSE;
}

//-------------------------------------------------------------------------------------------------
void zh2ResetAIDefense()
{
	for (Int i = 0; i < MAX_PLAYER_COUNT; ++i)
		for (Int s = 0; s < DIRS; ++s)
			s_threat[i][s] = 0;
}
