// FILE: ZH2CRCDump.cpp ///////////////////////////////////////////////////////////////////////////
// ZH2: debug breakdown of the game-logic CRC. See ZH2CRCDump.h.
///////////////////////////////////////////////////////////////////////////////////////////////////

#include "PreRTS.h"	// This must go first in EVERY cpp file in the GameEngine

#include "GameLogic/ZH2CRCDump.h"

#include <stdio.h>
#include <stdlib.h>

#include "Common/NameKeyGenerator.h"
#include "Common/Player.h"
#include "Common/PlayerList.h"
#include "Common/PlayerTemplate.h"
#include "Common/ThingTemplate.h"
#include "Common/XferCRC.h"
#include "GameLogic/AI.h"
#include "GameLogic/GameLogic.h"
#include "GameLogic/Object.h"
#include "GameLogic/PartitionManager.h"
#include "GameLogic/Module/BodyModule.h"

static UnsignedInt zh2CRCOf( Snapshot *s )
{
	XferCRC x;
	x.open( "zh2" );
	x.xferSnapshot( s );
	x.close();
	return x.getCRC();
}

static void writeDump( const char *path, UnsignedInt frame );

void zh2DumpCRC( UnsignedInt frame )
{
	static Int s_state = -1;	// -1 unknown, 0 off, 1 waiting, 2 done
	static char s_path[ 512 ];
	static UnsignedInt s_frame;
	if (s_state < 0)
	{
		const char *path = getenv( "ZH2_CRC_DUMP" );
		const char *f = getenv( "ZH2_CRC_DUMP_FRAME" );
		s_state = path && *path ? 1 : 0;
		if (path)
			strlcpy( s_path, path, sizeof(s_path) );
		s_frame = f ? (UnsignedInt)atoi( f ) : 0;
	}
	if (s_state != 1 || frame != s_frame)
		return;
	s_state = 2;
	writeDump( s_path, frame );
}

void zh2DumpCRCOnMismatch( UnsignedInt frame )
{
	const char *path = getenv( "ZH2_CRC_DUMP_MISMATCH" );
	if (path && *path)
		writeDump( path, frame );
}

static void writeDump( const char *path, UnsignedInt frame )
{
	FILE *fp = fopen( path, "w" );
	if (fp == nullptr)
		return;
	fprintf( fp, "frame %u total %08X seed %08X\n", frame, TheGameLogic->getCRC( CRC_RECALC ), GetGameLogicRandomSeedCRC() );
	for (Object *o = TheGameLogic->getFirstObject(); o; o = o->getNextObject())
	{
		const Coord3D *p = o->getPosition();
		const Player *owner = o->getControllingPlayer();
		fprintf( fp, "obj %u %s owner %d pos %.3f %.3f %.3f angle %.4f health %.2f bonus %X crc %08X\n",
			(UnsignedInt)o->getID(), o->getTemplate()->getName().str(), owner ? owner->getPlayerIndex() : -1,
			p->x, p->y, p->z, o->getOrientation(), o->getBodyModule() ? o->getBodyModule()->getHealth() : 0.0f,
			(UnsignedInt)o->getWeaponBonusCondition(), zh2CRCOf( o ) );
	}
	for (Int i = 0; i < ThePlayerList->getPlayerCount(); ++i)
	{
		Player *pl = ThePlayerList->getNthPlayer( i );
		fprintf( fp, "player %d %s template %s skill %d sciencePts %d crc %08X\n", i,
			TheNameKeyGenerator->keyToName( pl->getPlayerNameKey() ).str(),
			pl->getPlayerTemplate() ? pl->getPlayerTemplate()->getName().str() : "-",
			pl->getSkillPoints(), pl->getSciencePurchasePoints(), zh2CRCOf( pl ) );
	}
	fprintf( fp, "partition %08X\n", zh2CRCOf( ThePartitionManager ) );
	fprintf( fp, "ai %08X\n", zh2CRCOf( TheAI ) );
	fclose( fp );
}
