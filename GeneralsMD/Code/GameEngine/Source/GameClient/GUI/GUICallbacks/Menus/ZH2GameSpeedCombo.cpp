/*
**	Command & Conquer Generals Zero Hour(tm)
**	ZH 2.0 fork: the game speed dropdown of the skirmish and LAN game options screens (ZH2GameSpeedCombo.h).
*/

#include "PreRTS.h"	// This must go first in EVERY cpp file in the GameEngine

#include "GameClient/ZH2GameSpeedCombo.h"

#include "Common/NameKeyGenerator.h"
#include "GameClient/ChallengeGenerals.h"
#include "GameClient/DisplayString.h"
#include "GameClient/DisplayStringManager.h"
#include "GameClient/Gadget.h"
#include "GameClient/GadgetComboBox.h"
#include "GameClient/GadgetListBox.h"
#include "GameClient/GadgetSlider.h"
#include "GameClient/GadgetStaticText.h"
#include "GameClient/GameText.h"
#include "GameClient/GameWindow.h"
#include "GameClient/GameWindowManager.h"

static const char *const SKIRMISH_COMBO_NAME = "SkirmishGameOptionsMenu.wnd:ZH2ComboBoxGameSpeed";

static GameWindow *s_skirmishCombo = nullptr;
static GameWindow *s_skirmishSlider = nullptr;

/// the images of one part of a window on the same part of another
static void copyLook( GameWindow *dst, GameWindow *src )
{
	if (dst == nullptr || src == nullptr)
		return;
	WinInstanceData *d = dst->winGetInstanceData();
	const WinInstanceData *s = src->winGetInstanceData();
	for (Int i = 0; i < MAX_DRAW_DATA; ++i)
	{
		d->m_enabledDrawData[i] = s->m_enabledDrawData[i];
		d->m_disabledDrawData[i] = s->m_disabledDrawData[i];
		d->m_hiliteDrawData[i] = s->m_hiliteDrawData[i];
	}
	d->m_imageOffset = s->m_imageOffset;
}

/// instance data like src's (style, status, images, text colours, font), with a new name and no tooltip
static void cloneInstance( WinInstanceData *inst, const WinInstanceData *src, const char *name )
{
	inst->init();
	inst->m_style = src->m_style;
	inst->m_status = src->m_status;
	for (Int i = 0; i < MAX_DRAW_DATA; ++i)
	{
		inst->m_enabledDrawData[i] = src->m_enabledDrawData[i];
		inst->m_disabledDrawData[i] = src->m_disabledDrawData[i];
		inst->m_hiliteDrawData[i] = src->m_hiliteDrawData[i];
	}
	inst->m_enabledText = src->m_enabledText;
	inst->m_disabledText = src->m_disabledText;
	inst->m_hiliteText = src->m_hiliteText;
	inst->m_imeCompositeText = src->m_imeCompositeText;
	inst->m_imageOffset = src->m_imageOffset;
	inst->m_font = src->m_font;
	inst->m_headerTemplateName = src->m_headerTemplateName;
	inst->m_tooltipDelay = src->m_tooltipDelay;
	if (name != nullptr)
	{
		inst->m_decoratedNameString = name;
		inst->m_id = (Int)TheNameKeyGenerator->nameToKey( name );
	}
}

static void setTip( GameWindow *w, const UnicodeString& tip )
{
	if (w != nullptr && !tip.isEmpty())
		w->winSetTooltip( tip );
}

GameWindow *zh2MakeGameSpeedCombo( GameWindow *like, const char *name, Int x, Int y, Int w, Int h,
	const UnicodeString& tooltip, Bool enabled )
{
	if (like == nullptr || like->winGetParent() == nullptr)
		return nullptr;

	WinInstanceData inst;
	cloneInstance( &inst, like->winGetInstanceData(), name );

	// as GameWindowManagerScript does for a COMBOBOX; the combo box takes over entryData and listboxData
	const ComboBoxData *srcData = (const ComboBoxData *)like->winGetUserData();
	ComboBoxData data;
	memset( &data, 0, sizeof(data) );
	data.isEditable = FALSE;
	data.maxDisplay = (srcData && srcData->maxDisplay > 0) ? srcData->maxDisplay : 8;
	data.maxChars = 32;
	data.entryData = NEW EntryData;
	memset( data.entryData, 0, sizeof(EntryData) );
	data.entryData->maxTextLen = data.maxChars;
	data.listboxData = NEW ListboxData;
	memset( data.listboxData, 0, sizeof(ListboxData) );
	data.listboxData->listLength = CHALLENGE_SPEED_PRESET_COUNT;
	data.listboxData->scrollBar = 1;
	data.listboxData->forceSelect = 1;
	data.listboxData->columns = 1;

	GameWindow *combo = TheWindowManager->gogoGadgetComboBox( like->winGetParent(), like->winGetStatus(), x, y, w, h,
		&inst, &data, like->winGetFont(), FALSE );
	if (combo == nullptr)
		return nullptr;
	combo->winSetWindowId( inst.m_id );

	copyLook( GadgetComboBoxGetDropDownButton( combo ), GadgetComboBoxGetDropDownButton( like ) );
	copyLook( GadgetComboBoxGetEditBox( combo ), GadgetComboBoxGetEditBox( like ) );
	GameWindow *list = GadgetComboBoxGetListBox( combo );
	GameWindow *likeList = GadgetComboBoxGetListBox( like );
	if (list != nullptr && likeList != nullptr)
	{
		copyLook( list, likeList );
		copyLook( GadgetListBoxGetUpButton( list ), GadgetListBoxGetUpButton( likeList ) );
		copyLook( GadgetListBoxGetDownButton( list ), GadgetListBoxGetDownButton( likeList ) );
		GameWindow *slider = GadgetListBoxGetSlider( list );
		GameWindow *likeSlider = GadgetListBoxGetSlider( likeList );
		copyLook( slider, likeSlider );
		if (slider != nullptr && likeSlider != nullptr)
			copyLook( slider->winGetChild(), likeSlider->winGetChild() );
	}

	setTip( combo, tooltip );
	setTip( GadgetComboBoxGetDropDownButton( combo ), tooltip );
	setTip( GadgetComboBoxGetEditBox( combo ), tooltip );
	setTip( list, tooltip );

	combo->winEnable( enabled );
	// "1.0x" ... "2.0x", as on the Spec Ops screen and in the campaign hub
	const Color color = enabled ? combo->winGetEnabledTextColor() : combo->winGetDisabledTextColor();
	for (Int i = 0; i < CHALLENGE_SPEED_PRESET_COUNT; ++i)
	{
		const Int fps = ChallengeSpeedPresetFps[i];
		const Int tenths = (fps * 10 + LOGICFRAMES_PER_SECOND / 2) / LOGICFRAMES_PER_SECOND;
		UnicodeString text;
		text.format( L"%d.%d\x00D7", tenths / 10, tenths % 10 );
		const Int index = GadgetComboBoxAddEntry( combo, text, color );
		GadgetComboBoxSetItemData( combo, index, (void *)(intptr_t)fps );
	}
	return combo;
}

Int zh2GameSpeedComboShow( GameWindow *combo, Int fps )
{
	if (combo == nullptr)
		return 0;
	const Int count = GadgetComboBoxGetLength( combo );
	Int best = -1, bestFps = 0;
	for (Int i = 0; i < count; ++i)
	{
		const Int itemFps = (Int)(intptr_t)GadgetComboBoxGetItemData( combo, i );
		if (best < 0 || abs( itemFps - fps ) < abs( bestFps - fps ))
		{
			best = i;
			bestFps = itemFps;
		}
	}
	if (best >= 0)
	{
		Int current = -1;
		GadgetComboBoxGetSelectedPos( combo, &current );
		if (current != best)
			GadgetComboBoxSetSelectedPos( combo, best, TRUE );	// TRUE: no GCM_SELECTED
	}
	return bestFps;
}

Int zh2GameSpeedComboFps( GameWindow *combo )
{
	if (combo == nullptr)
		return 0;
	Int index = -1;
	GadgetComboBoxGetSelectedPos( combo, &index );
	if (index < 0)
		return 0;
	return (Int)(intptr_t)GadgetComboBoxGetItemData( combo, index );
}

GameWindow *zh2CloneStaticText( GameWindow *like, Int x, Int y, Int w, Int h, const UnicodeString& text,
	const UnicodeString& tooltip )
{
	if (like == nullptr || like->winGetParent() == nullptr || !BitIsSet( like->winGetStyle(), GWS_STATIC_TEXT ))
		return nullptr;
	WinInstanceData inst;
	cloneInstance( &inst, like->winGetInstanceData(), nullptr );
	TextData data;
	memset( &data, 0, sizeof(data) );
	if (const TextData *src = (const TextData *)like->winGetUserData())
	{
		data.centered = src->centered;
		data.centeredVertically = src->centeredVertically;
		data.leftMargin = src->leftMargin;
		data.topMargin = src->topMargin;
	}
	data.centered = TRUE;	// as the skirmish "Game Speed" label
	GameWindow *label = TheWindowManager->gogoGadgetStaticText( like->winGetParent(), like->winGetStatus(), x, y, w, h,
		&inst, &data, like->winGetFont(), FALSE );
	if (label == nullptr)
		return nullptr;
	GadgetStaticTextSetText( label, text );
	setTip( label, tooltip );
	return label;
}

GameWindow *zh2FindLabelLeftOf( GameWindow *control )
{
	if (control == nullptr || control->winGetParent() == nullptr)
		return nullptr;
	Int x, y, w, h;
	control->winGetPosition( &x, &y );
	control->winGetSize( &w, &h );
	const Int slack = max( 2, h / 6 );
	for (GameWindow *child = control->winGetParent()->winGetChild(); child != nullptr; child = child->winGetNext())
	{
		if (child == control || !BitIsSet( child->winGetStyle(), GWS_STATIC_TEXT ))
			continue;
		Int cx, cy, cw, ch;
		child->winGetPosition( &cx, &cy );
		child->winGetSize( &cw, &ch );
		if (abs( cx + cw - x ) <= slack && abs( cy - y ) <= slack)
			return child;
	}
	return nullptr;
}

/// width of a static text's text on one line
static Int textWidth( GameWindow *label )
{
	DisplayString *ds = TheDisplayStringManager->newDisplayString();
	ds->setFont( label->winGetFont() );
	ds->setText( GadgetStaticTextGetText( label ) );
	const Int w = ds->getWidth();
	TheDisplayStringManager->freeDisplayString( ds );
	return w;
}

/// a label as wide as its text plus pad, at x, as high as the row (text centred); returns its right edge
static Int placeLabel( GameWindow *label, Int x, Int y, Int h, Int pad )
{
	if (TextData *data = (TextData *)label->winGetUserData())
	{
		data->centered = TRUE;
		data->centeredVertically = TRUE;
	}
	const Int w = textWidth( label ) + 2 * pad + 2;
	label->winSetSize( w, h );
	label->winSetPosition( x, y );
	GadgetStaticTextSetText( label, GadgetStaticTextGetText( label ) );	// wrap again at the new width
	return x + w;
}

/// a combo box only as high as its text needs (the entry draws it 5 pixels from the top at any height, so the
/// retail 24/600 of the screen left most of the box empty at 4K), centred on the row band y..y+h
static void fitComboHeight( GameWindow *combo, Int x, Int y, Int h )
{
	Int w, oldH;
	combo->winGetSize( &w, &oldH );
	const Int fontH = TheWindowManager->winFontHeight( combo->winGetFont() );
	const Int newH = min( h, fontH + 10 + fontH / 6 );
	combo->winSetSize( w, newH );
	if (GameWindow *button = GadgetComboBoxGetDropDownButton( combo ))
	{
		Int bw, bh;
		button->winGetSize( &bw, &bh );
		button->winSetSize( bw, newH );
		button->winSetPosition( w - bw, 0 );
	}
	if (GameWindow *edit = GadgetComboBoxGetEditBox( combo ))
	{
		Int ew, eh;
		edit->winGetSize( &ew, &eh );
		edit->winSetSize( ew, newH );	// the closed combo box takes this height back after the list closes
	}
	combo->winSetPosition( x, y + (h - newH) / 2 );
}

void zh2LayoutOptionsRow( Int left, GameWindow *speedLabel, GameWindow *speed, GameWindow *cashLabel, GameWindow *cash,
	GameWindow *superweapons )
{
	if (speedLabel == nullptr || speed == nullptr || cashLabel == nullptr || cash == nullptr || superweapons == nullptr)
		return;
	Int x, y, w, h, cx, cy, cw, ch, sx, sy;
	speed->winGetPosition( &x, &y );
	speed->winGetSize( &w, &h );
	cash->winGetPosition( &cx, &cy );
	cash->winGetSize( &cw, &ch );
	superweapons->winGetPosition( &sx, &sy );
	const Int pad = max( 6, ch / 6 );	// the static text draw wraps at its width - 10

	// [Game Speed][1.0x v]      [Starting Cash][$10000 v]      [ ] Limit superweapons
	x = placeLabel( speedLabel, left, cy, ch, pad );
	fitComboHeight( speed, x, cy, ch );
	const Int speedEnd = x + w;
	const Int cashLabelW = textWidth( cashLabel ) + 2 * pad + 2;
	Int groupX = speedEnd + (sx - speedEnd - (cashLabelW + cw)) / 2;
	if (groupX < speedEnd + 2 * pad)
		groupX = speedEnd + 2 * pad;
	x = placeLabel( cashLabel, groupX, cy, ch, pad );
	fitComboHeight( cash, x, cy, ch );
	if (x + cw + 2 * pad > sx)
		superweapons->winSetPosition( x + cw + 2 * pad, sy );	// long translations: push the checkbox right
}

void zh2SkirmishGameSpeedInit( GameWindow *slider, GameWindow *sliderText, GameWindow *startingCash,
	GameWindow *superweapons )
{
	s_skirmishCombo = nullptr;
	s_skirmishSlider = nullptr;
	if (slider == nullptr || startingCash == nullptr || slider->winGetParent() != startingCash->winGetParent())
		return;	// not the retail layout: keep the slider

	// where the slider starts, in the starting cash row, as wide as the starting cash dropdown
	Int sx, sy, cx, cy, cw, ch;
	slider->winGetPosition( &sx, &sy );
	startingCash->winGetPosition( &cx, &cy );
	startingCash->winGetSize( &cw, &ch );
	const UnicodeString tip = TheGameText->fetch( "GUI:AdjustGameSpeed" );
	s_skirmishCombo = zh2MakeGameSpeedCombo( startingCash, SKIRMISH_COMBO_NAME, sx, cy, cw, ch, tip, TRUE );
	if (s_skirmishCombo == nullptr)
		return;
	s_skirmishSlider = slider;
	slider->winHide( TRUE );
	if (sliderText != nullptr)
		sliderText->winHide( TRUE );

	// the row as on the LAN screen, starting under the player name column
	GameWindow *parent = slider->winGetParent();
	GameWindow *speedLabel = TheWindowManager->winGetWindowFromId( parent,
		TheNameKeyGenerator->nameToKey( "SkirmishGameOptionsMenu.wnd:StaticTextBattleHonors1" ) );
	GameWindow *name = TheWindowManager->winGetWindowFromId( parent,
		TheNameKeyGenerator->nameToKey( "SkirmishGameOptionsMenu.wnd:TextEntryPlayerName" ) );
	if (speedLabel != nullptr && name != nullptr && speedLabel->winGetParent() == parent && name->winGetParent() == parent)
	{
		Int nx, ny;
		name->winGetPosition( &nx, &ny );
		zh2LayoutOptionsRow( nx, speedLabel, s_skirmishCombo, zh2FindLabelLeftOf( startingCash ), startingCash, superweapons );
	}

	// the slider holds the value (start, saved preference): snap it to the nearest preset
	GadgetSliderSetPosition( slider, zh2GameSpeedComboShow( s_skirmishCombo, GadgetSliderGetPosition( slider ) ) );
}

void zh2SkirmishGameSpeedDeinit()
{
	s_skirmishCombo = nullptr;	// the layout destroys it
	s_skirmishSlider = nullptr;
}

Bool zh2SkirmishGameSpeedSelected( GameWindow *control )
{
	if (control == nullptr || control != s_skirmishCombo)
		return FALSE;
	const Int fps = zh2GameSpeedComboFps( s_skirmishCombo );
	if (fps > 0 && s_skirmishSlider != nullptr)
		GadgetSliderSetPosition( s_skirmishSlider, fps );
	return TRUE;
}
