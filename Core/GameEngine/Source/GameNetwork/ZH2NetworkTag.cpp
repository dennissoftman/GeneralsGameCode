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

AsciiString zh2NetworkTagOption()
{
	static AsciiString s_option;
	if (s_option.isEmpty())
		s_option.format("Z2=%08X;", zh2ComputeTag());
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
