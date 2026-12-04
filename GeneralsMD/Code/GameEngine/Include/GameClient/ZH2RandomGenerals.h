// FILE: ZH2RandomGenerals.h //////////////////////////////////////////////////////////////////////
// ZH2: skirmish Random that varies more, and Random USA / Random China / Random GLA.
//
// Retail resolved each Random slot on its own at game start, evenly among all generals, with the
// first numbers of the game's random sequence (its own comment calls them "horribly nonrandom"). So
// two players often got the same general and the same ones came up game after game.
//
// Now the skirmish setup screen resolves Random slots when Start is pressed, with a proper random
// source:
// - each general's weight is 1, x0.1 for every player already on it in this game (so duplicates are
//   rare but possible), and lower if that player got it lately from Random: your own last random
//   generals x0.15 / x0.4 / x0.4 / x0.7 / x0.7, the AIs' last 8 random picks x0.3 (3 newest) or x0.6
//   (Skirmish.ini: ZH2RandomHistoryYou, ZH2RandomHistory);
// - the side list has Random USA / China / GLA right under Random (one per base side the data has
//   a string for, "GUI:ZH2Random<BaseSide>"): the same rules among that nation's generals;
// - only generals the side list offers count (not locked ones such as the Boss).
// The resolved generals go into the game setup before it starts, so replays, Restart and multiplayer
// determinism are untouched (it is all client side, before the game). A slot that was random still
// shows "Random" to its enemies on the loading screen, and counts as a game played as random.
// The chosen nation of a Random slot is kept here per slot (the slot itself holds Random) and saved in
// Skirmish.ini (ZH2RandomNations). Skirmish only: LAN games keep the retail Random.
///////////////////////////////////////////////////////////////////////////////////////////////////

#pragma once

class GameInfo;
class GameWindow;
class SkirmishPreferences;

enum { ZH2_RANDOM_NATION_ITEM = -10 };	///< side-list item data of Random <nation n>: ZH2_RANDOM_NATION_ITEM - n

/// add the Random <nation> entries to a skirmish side list (after Random)
void zh2AddRandomNationEntries( GameWindow *combo, const GameInfo *game, Color color );
/// side-list item data -> nation (TRUE) or not a Random <nation> entry (FALSE)
Bool zh2RandomNationFromItem( Int itemData, Int *nation );
/// the nation of skirmish slot `slot`'s Random, -1 for any
Int zh2GetRandomNation( Int slot );
void zh2SetRandomNation( Int slot, Int nation );
/// the side-list item data to show for a skirmish slot holding `playerTemplate`
Int zh2SideItemForSlot( Int slot, Int playerTemplate );
/// Skirmish.ini
void zh2LoadRandomNations( const SkirmishPreferences& prefs );
void zh2SaveRandomNations( SkirmishPreferences& prefs );
/// Start pressed: give every Random slot its general
void zh2ResolveRandomGenerals( GameInfo *game );
