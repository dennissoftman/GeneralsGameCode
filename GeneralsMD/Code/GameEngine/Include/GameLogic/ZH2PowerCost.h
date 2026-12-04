// ZH2: paid special powers (C&C 3 style). A SpecialPower template can carry "ZH2Cost = <money>": using
// the power then costs that much, and it can't be used without the money. Hooks (search for "ZH2:"):
// SpecialPower.cpp (field parse), SpecialPowerModule.cpp (refuse and charge), ScriptActions.cpp (script
// scope, skirmish AI), ControlBarCommand.cpp (greyed button) and ControlBarPopupDescription.cpp (tooltip).
//
// Who pays: every player in every game mode, the skirmish AI included. Powers that a mission script fires
// for a player that isn't a skirmish AI (campaign events, cinematics) stay free, so missions play as built.
#pragma once

class INI;
class Object;
class Player;
class SpecialPowerTemplate;
class CommandButton;
class UnicodeString;

// FieldParse for "ZH2Cost" in SpecialPower.ini. The cost is kept in a side table keyed by template ID,
// so SpecialPowerTemplate's layout doesn't change.
void zh2ParsePowerCost(INI *ini, void *instance, void *store, const void *userData);

// Money a use of this power costs (0 = free).
UnsignedInt zh2PowerCost(const SpecialPowerTemplate *power);

// True when the player has the money for one use (always true for free powers).
Bool zh2CanAffordSpecialPower(const Player *player, const SpecialPowerTemplate *power);

// Logic: may 'source' use 'power' now, money-wise? Refusing tells the local player (EVA + message).
Bool zh2PowerCostAllows(const Object *source, const SpecialPowerTemplate *power);

// Logic: the power is being used, charge for it.
void zh2PayForSpecialPower(Object *source, const SpecialPowerTemplate *power);

// Set while a script action runs (ScriptActions::executeAction).
class ZH2ScriptPowerScope
{
public:
	ZH2ScriptPowerScope();
	~ZH2ScriptPowerScope();
};

// The skirmish AI script library. Retail ships it as a loose file, which beats any .big, so ZH2 ships its
// version (the AI also fires the campaign powers) as Data\Scripts\ZH2SkirmishScripts.scb in !ZH2.big and
// uses it when present, except under a mod that ships its own library (its AI is made for its units).
const char *zh2SkirmishScriptsPath();

// Control bar tooltip: fills in the cost line for a paid power button and notes when it can't be afforded.
void zh2AddSpecialPowerCostToTooltip(const CommandButton *button, const Player *player,
	UnsignedInt &costToBuild, UnicodeString &cost, UnicodeString &descrip);
