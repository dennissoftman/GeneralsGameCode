/*
**	Command & Conquer Generals Zero Hour(tm)
**	ZH 2.0 fork: which games a ZH 2.0 build may play over LAN. See ZH2NetworkTag.h.
*/

#include "PreRTS.h"	// This must go first in EVERY cpp file in the GameEngine

#include "GameNetwork/ZH2NetworkTag.h"

#include "Common/crc.h"
#include "Common/file.h"
#include "Common/FileSystem.h"
#include "Common/GlobalData.h"
#include "Common/ZH2Mods.h"
#include "GameClient/GameText.h"

static UnsignedInt zh2ComputeTag()
{
	CRC crc;
	Char path[_MAX_PATH];
	GetModuleFileName(nullptr, path, sizeof(path));
	File *fp = TheFileSystem->openFile(path, File::READ | File::BINARY);
	if (fp != nullptr)
	{
		static unsigned char block[65536];
		Int amtRead;
		while ((amtRead = fp->read(block, sizeof(block))) > 0)
			crc.computeCRC(block, amtRead);
		fp->close();
	}
	else
	{
		DEBUG_CRASH(("ZH2: can't read the executable for the network tag"));
	}
	const UnsignedInt iniCRC = TheGlobalData->m_iniCRC;
	crc.computeCRC(&iniCRC, sizeof(iniCRC));
	// the engine's exe CRC adds the skirmish AI scripts (ZH2SkirmishScripts.scb in !ZH2.big), which the INI CRC misses
	const UnsignedInt exeCRC = TheGlobalData->m_exeCRC;
	crc.computeCRC(&exeCRC, sizeof(exeCRC));
	// a mod's art, maps and strings aren't in the INI CRC: its file list keeps different mods apart (no mod: unchanged tag)
	const UnsignedInt modCRC = zh2ModContentCRC();
	if (modCRC != 0)
		crc.computeCRC(&modCRC, sizeof(modCRC));
	return crc.get();
}

static UnsignedInt zh2Tag()
{
	static UnsignedInt s_tag = 0;
	static Bool s_done = FALSE;
	if (!s_done)
	{
		s_tag = zh2ComputeTag();
		s_done = TRUE;
	}
	return s_tag;
}

AsciiString zh2NetworkTagOption()
{
	static AsciiString s_option;
	if (s_option.isEmpty())
		s_option.format("Z2=%08X;", zh2Tag());
	return s_option;
}

Bool zh2HasMatchingNetworkTag( const AsciiString& options )
{
	// the tag is always the last option ("...;Z2=XXXXXXXX;")
	const AsciiString tag = zh2NetworkTagOption();
	const Int len = options.getLength();
	const Int tagLen = tag.getLength();
	if (len < tagLen + 1)
		return FALSE;
	const char *s = options.str();
	return s[len - tagLen - 1] == ';' && strcmp(s + len - tagLen, tag.str()) == 0;
}

// a join request carries this in iniCRC: "the exe CRC field is a ZH 2.0 network tag"
static const UnsignedInt ZH2_JOIN_MARK = 0x5A48325Fu;	// "ZH2_"

AsciiString zh2OwnModName()
{
	if (!zh2ModIsActive())
		return AsciiString::TheEmptyString;
	// as it can travel in game options and a join request: no separators, short
	AsciiString name;
	const AsciiString &raw = zh2ModActive().name;
	for (Int i = 0; i < raw.getLength() && name.getLength() < 22; ++i)
	{
		const char c = raw.getCharAt(i);
		name.concat( (c == ';' || c == '=' || c == ',' || (unsigned char)c < 32 || (unsigned char)c > 126) ? '_' : c );
	}
	return name;
}

AsciiString zh2ModNameOption()
{
	const AsciiString name = zh2OwnModName();
	if (name.isEmpty())
		return AsciiString::TheEmptyString;
	AsciiString s;
	s.format("ZM=%s;", name.str());
	return s;
}

AsciiString zh2ModNameFromOptions( const AsciiString& options )
{
	const char *s = options.str();
	const char *at = strstr(s, "ZM=");
	while (at != nullptr && at != s && at[-1] != ';')
		at = strstr(at + 1, "ZM=");
	if (at == nullptr)
		return AsciiString::TheEmptyString;
	at += 3;
	const char *end = strchr(at, ';');
	AsciiString name;
	name.set(at, end != nullptr ? (Int)(end - at) : (Int)strlen(at));
	return name;
}

UnicodeString zh2ModNameForPlayers( const AsciiString& modName )
{
	if (modName.isEmpty())
		return TheGameText->fetch("GUI:ZH2NoMod");
	UnicodeString u;
	u.translate(modName);
	return u;
}

void zh2FillJoinRequest( UnsignedInt *exeCRC, UnsignedInt *iniCRC, char *serial, Int serialSize )
{
	*exeCRC = zh2Tag();
	*iniCRC = ZH2_JOIN_MARK;
	strlcpy(serial, zh2OwnModName().str(), serialSize);
}

Bool zh2JoinRequestFromZH2( UnsignedInt iniCRC )
{
	return iniCRC == ZH2_JOIN_MARK;
}

Bool zh2JoinRequestMatches( UnsignedInt exeCRC, UnsignedInt iniCRC )
{
	return iniCRC == ZH2_JOIN_MARK && exeCRC == zh2Tag();
}
