// FILE: ZH2SkirmishSides.cpp /////////////////////////////////////////////////////////////////////
// ZH2: skirmish AI on maps that lack the skirmish AI sides. See ZH2SkirmishSides.h.
///////////////////////////////////////////////////////////////////////////////////////////////////

#include "PreRTS.h"	// This must go first in EVERY cpp file in the GameEngine

#include "GameLogic/ZH2SkirmishSides.h"

#include <vector>

#include "Common/DataChunk.h"
#include "Common/MapReaderWriterInfo.h"
#include "Common/PlayerTemplate.h"
#include "Common/WellKnownKeys.h"
#include "GameLogic/SidesList.h"
#include "GameLogic/ZH2PowerCost.h"

namespace
{
	std::vector<AsciiString> s_adopted;

	/// the "ScriptsPlayers" chunk of the script library: the names of the sides its scripts are for
	/// ("SkirmishAmerica", ...; the dicts Zero Hour can store there are empty in the retail library)
	Bool parseLibraryPlayers( DataChunkInput &file, DataChunkInfo *info, void *userData )
	{
		std::vector<AsciiString> *out = (std::vector<AsciiString> *)userData;
		const Int readDicts = info->version >= 2 ? file.readInt() : 0;
		const Int numNames = file.readInt();
		for (Int i = 0; i < numNames; ++i)
		{
			out->push_back( file.readAsciiString() );
			if (readDicts)
				file.readDict();
		}
		return true;
	}

	AsciiString templateSide( const AsciiString& faction )
	{
		const PlayerTemplate *pt = ThePlayerTemplateStore->findPlayerTemplate( NAMEKEY( faction ) );
		return pt ? pt->getSide() : AsciiString::TheEmptyString;
	}
}

//-------------------------------------------------------------------------------------------------
void SidesList::zh2AdoptSkirmishSide( const Dict *d )
{
	const AsciiString side = templateSide( d->getAsciiString( TheKey_playerFaction ) );
	// a side of the same faction the map has but that isn't a skirmish side ("PlyrChina"): it would be
	// picked for the AI player first, so the library's side takes its place
	for (Int i = 0; i < m_numSkirmishSides; ++i)
	{
		Dict *cur = m_skirmishSides[i].getDict();
		if (cur->getAsciiString( TheKey_playerName ).startsWith( "Skirmish" ))
			continue;
		const AsciiString faction = cur->getAsciiString( TheKey_playerFaction );
		if (faction == "FactionCivilian" || templateSide( faction ) != side)
			continue;
		m_skirmishSides[i].init( d );
		return;
	}
	if (m_numSkirmishSides < MAX_PLAYER_COUNT)
		m_skirmishSides[m_numSkirmishSides++].init( d );
}

//-------------------------------------------------------------------------------------------------
Bool zh2AdoptMissingSkirmishSides( SidesList *sides )
{
	s_adopted.clear();

	std::vector<AsciiString> names;
	CachedFileInputStream stream;
	if (!stream.open( zh2SkirmishScriptsPath() ))
		return FALSE;
	DataChunkInput file( &stream );
	file.registerParser( "ScriptsPlayers", AsciiString::TheEmptyString, parseLibraryPlayers );
	if (!file.parse( &names ))
		return FALSE;

	for (size_t i = 0; i < names.size(); ++i)
	{
		// "Skirmish<X>" is the side for player template "Faction<X>"
		const AsciiString& name = names[i];
		if (!name.startsWith( "Skirmish" ) || sides->findSkirmishSideInfo( name ) != nullptr)
			continue;
		AsciiString faction( "Faction" );
		faction.concat( name.str() + 8 );
		if (templateSide( faction ).isEmpty())
			continue;
		UnicodeString displayName;
		displayName.translate( name );
		Dict d;
		d.setAsciiString( TheKey_playerName, name );
		d.setBool( TheKey_playerIsHuman, false );
		d.setUnicodeString( TheKey_playerDisplayName, displayName );
		d.setAsciiString( TheKey_playerFaction, faction );
		d.setAsciiString( TheKey_playerAllies, AsciiString::TheEmptyString );
		d.setAsciiString( TheKey_playerEnemies, AsciiString::TheEmptyString );
		sides->zh2AdoptSkirmishSide( &d );
		s_adopted.push_back( name );
	}
	return !s_adopted.empty();
}

//-------------------------------------------------------------------------------------------------
Bool zh2IsAdoptedSkirmishSide( const AsciiString& playerName )
{
	for (size_t i = 0; i < s_adopted.size(); ++i)
	{
		if (s_adopted[i] == playerName)
			return TRUE;
	}
	return FALSE;
}
