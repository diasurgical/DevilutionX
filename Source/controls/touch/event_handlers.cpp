#include "controls/touch/event_handlers.h"

#ifdef USE_SDL3
#include <SDL3/SDL_events.h>
#include <SDL3/SDL_version.h>
#else
#include <SDL.h>
#endif

#include "control/control.hpp"
#include "controls/plrctrls.h"
#include "cursor.h"
#include "diablo.h"
#include "doom.h"
#include "engine/render/primitive_render.hpp"
#include "engine/render/scrollrt.h"
#include "game_mode.hpp"
#include "gmenu.h"
#include "inv.h"
#include "minitext.h"
#include "panels/quest_log.hpp"
#include "panels/spell_book.hpp"
#include "panels/spell_list.hpp"
#include "qol/stash.h"
#include "qol/visual_store.h"
#include "stores.h"
#include "utils/display.h"
#include "utils/is_of.hpp"
#include "utils/sdl_compat.h"
#include "utils/ui_fwd.h"

namespace devilution {

namespace {

#if SDL_VERSION_ATLEAST(2, 0, 0)
using SdlEventType = uint16_t;
#else
using SdlEventType = uint8_t;
#endif

VirtualGamepadEventHandler Handler(&VirtualGamepadState);

Point ScaleToScreenCoordinates(float x, float y)
{
	return Point {
		(int)round(x * gnScreenWidth),
		(int)round(y * gnScreenHeight)
	};
}

constexpr bool IsFingerDown(const SDL_Event &event)
{
	return event.type == SDL_EVENT_FINGER_DOWN;
}

constexpr bool IsFingerUp(const SDL_Event &event)
{
	return event.type == SDL_EVENT_FINGER_UP;
}

constexpr bool IsFingerMotion(const SDL_Event &event)
{
	return event.type == SDL_EVENT_FINGER_MOTION;
}

constexpr SDL_FingerID FingerId(const SDL_TouchFingerEvent &event)
{
#ifdef USE_SDL3
	return event.fingerID;
#else
	return event.fingerId;
#endif
}

void SimulateMouseMovement(const SDL_Event &event)
{
	const Point position = ScaleToScreenCoordinates(event.tfinger.x, event.tfinger.y);

	const bool isInMainPanel = GetMainPanel().contains(position);
	const bool isInLeftPanel = GetLeftPanel().contains(position);
	const bool isInRightPanel = GetRightPanel().contains(position);
	if (IsStashOpen) {
		if (!SpellSelectFlag && !isInMainPanel && !isInLeftPanel && !isInRightPanel)
			return;
	} else if (invflag) {
		if (!SpellSelectFlag && !isInMainPanel && !isInRightPanel)
			return;
	}

	MousePosition = position;

	SetPointAndClick(true);

	InvalidateInventorySlot();
}

bool HandleGameMenuInteraction(const SDL_Event &event)
{
	if (!gmenu_is_active())
		return false;
	if (IsFingerDown(event) && gmenu_left_mouse(true))
		return true;
	if (IsFingerMotion(event) && gmenu_on_mouse_move())
		return true;
	return IsFingerUp(event) && gmenu_left_mouse(false);
}

bool HandleStoreInteraction(const SDL_Event &event)
{
	if (!IsPlayerInStore())
		return false;
	if (IsFingerDown(event))
		CheckStoreBtn();
	return true;
}

void HandleSpellBookInteraction(const SDL_Event &event)
{
	if (!SpellbookFlag)
		return;

	if (IsFingerUp(event))
		CheckSBook();
}

bool HandleSpeedBookInteraction(const SDL_Event &event)
{
	if (!SpellSelectFlag)
		return false;
	if (IsFingerUp(event))
		SetSpell();
	return true;
}

void HandleBottomPanelInteraction(const SDL_Event &event)
{
	if (!gbRunGame || !MyPlayer->HoldItem.isEmpty())
		return;

	ResetMainPanelButtons();

	if (!IsFingerUp(event)) {
		SpellSelectFlag = true;
		CheckMainPanelButton();
		SpellSelectFlag = false;
	} else {
		CheckMainPanelButton();
		if (MainPanelButtonDown)
			CheckMainPanelButtonUp();
	}
}

void HandleCharacterPanelInteraction(const SDL_Event &event)
{
	if (!CharFlag)
		return;

	if (IsFingerDown(event))
		CheckChrBtns();
	else if (IsFingerUp(event) && CharPanelButtonActive)
		ReleaseChrBtns(false);
}

void HandleStashPanelInteraction(const SDL_Event &event)
{
	if (!IsStashOpen || !MyPlayer->HoldItem.isEmpty())
		return;

	if (!IsFingerUp(event)) {
		CheckStashButtonPress(MousePosition);
	} else {
		CheckStashButtonRelease(MousePosition);
	}
}

SdlEventType GetDeactivateEventType()
{
	static const SdlEventType customEventType = SDL_RegisterEvents(1);
	return customEventType;
}

bool IsDeactivateEvent(const SDL_Event &event)
{
	return event.type == GetDeactivateEventType();
}

/**
 * @brief Screen position of a touch event.
 * @param event Touch event with normalised finger coordinates.
 * @return the touch position in screen pixels, the space MousePosition uses.
 */
Point TouchPosition(const SDL_Event &event)
{
	return ScaleToScreenCoordinates(event.tfinger.x, event.tfinger.y);
}

/**
 * @brief Whether a menu, panel or player state owns the touch input.
 *
 * The same touch works the menu or panel that is open, so it must not click the world.
 * @return true when a touch on the world must not become a mouse click.
 */
bool IsUiBlockingPlayfieldTouch()
{
	return !gbRunGame || gmenu_is_active() || IsPlayerInStore() || invflag || SpellSelectFlag || SpellbookFlag
	    || CharFlag || QuestLogIsOpen || IsStashOpen || IsVisualStoreOpen || DoomFlag
	    || qtextflag || MyPlayerIsDead || ChatFlag || PauseMode == 2;
}

/**
 * @brief Whether the position is over the game world instead of a panel.
 * @param position Screen position to test.
 * @return true when no panel is drawn at the position.
 */
bool IsPlayfieldPosition(Point position)
{
	if (GetMainPanel().contains(position))
		return false;
	if (IsLeftPanelOpen() && GetLeftPanel().contains(position))
		return false;
	if (IsRightPanelOpen() && GetRightPanel().contains(position))
		return false;
	return true;
}

/**
 * @brief A finger that is currently pressing the game world.
 *
 * The finger is tracked by id so that another finger, e.g. one on the gamepad, does not
 * take the press over and the press is released by the finger that started it.
 */
struct FingerPress {
	SDL_FingerID fingerId {}; ///< The finger holding the press down
	bool active = false;      ///< Whether the press is still held down
};

/** @brief The touch press that is currently holding the left mouse button down. */
FingerPress playfieldPress;

/**
 * @brief Feeds a touch on the game world into the mouse button handlers.
 *
 * Touching the world is the same as pressing the left mouse button: on touch
 * down the hero starts walking, or attacks/operates whatever is under the
 * finger, using the same pathfinding as a mouse click. While the finger stays
 * down the existing mouse hold logic keeps the target and repeats the action,
 * so dragging the finger steers the walk and holding it on a monster keeps
 * attacking that monster.
 *
 * @param event Finger event to handle.
 * @return true when the touch was handled as a press in the world.
 */
bool HandlePlayfieldTouch(const SDL_Event &event)
{
	const Point position = TouchPosition(event);

	if (IsFingerDown(event)) {
		if (playfieldPress.active)
			return false;
		if (!IsPlayfieldPosition(position) || IsUiBlockingPlayfieldTouch())
			return false;

		playfieldPress = { FingerId(event.tfinger), true };

		if (sgbMouseDown != CLICK_NONE)
			return true;

		// The cursor state has not been recalculated for the new touch
		// position yet, so the click would be applied to the previous cursor.
		CheckCursMove();
		SimulateLeftMouseDown(static_cast<uint16_t>(SDL_GetModState()));
		return true;
	}

	if (!playfieldPress.active || FingerId(event.tfinger) != playfieldPress.fingerId)
		return false;

	if (IsFingerUp(event)) {
		playfieldPress.active = false;
		if (sgbMouseDown != CLICK_LEFT)
			return true;
		SimulateLeftMouseUp(static_cast<uint16_t>(SDL_GetModState()));
		return true;
	}

	return IsFingerMotion(event);
}

/**
 * @brief Handles a touch on the belt.
 *
 * While the inventory is closed a tap on a belt slot uses the item, the same
 * as a belt hotkey does. While the inventory is open the tap lifts the item
 * onto the cursor, the same as a left click, so that the item can be put into
 * an inventory slot with the next tap.
 *
 * @param event Finger event to handle.
 * @return true when the touch was on a belt slot.
 */
bool HandleBeltInteraction(const SDL_Event &event)
{
	if (!IsFingerDown(event))
		return false;

	if (!GetMainPanel().contains(TouchPosition(event)))
		return false;

	// The cursor state has not been recalculated for the new touch position
	// yet, so pcursinvitem would still be the item of the previous position.
	CheckCursMove();

	if (pcursinvitem < INVITEM_BELT_FIRST || pcursinvitem > INVITEM_BELT_LAST)
		return false;

	if (invflag) {
		CheckInvItem();
		return true;
	}

	// A belt hotkey only uses an item that is actually in the slot.
	const Player &myPlayer = *MyPlayer;
	const Item &beltItem = myPlayer.SpdList[pcursinvitem - INVITEM_BELT_FIRST];
	if (!beltItem.isEmpty())
		UseInvItem(pcursinvitem);
	return true;
}

/**
 * @brief Handles a touch on the inventory panel.
 *
 * An item lifted from the belt is put into the inventory slot that is tapped,
 * the same as a left click puts the item into the slot under the mouse.
 *
 * @param event Finger event to handle.
 * @return true when the touch put the held item into the inventory.
 */
bool HandleInventoryInteraction(const SDL_Event &event)
{
	if (!IsFingerDown(event) || !invflag)
		return false;
	if (MyPlayer->HoldItem.isEmpty())
		return false;
	if (!GetRightPanel().contains(TouchPosition(event)))
		return false;

	CheckInvItem();
	return true;
}

} // namespace

void HandleTouchEvent(const SDL_Event &event)
{
	SetPointAndClick(false);

	if (Handler.Handle(event)) {
		return;
	}

	if (!IsFingerDown(event) && !IsFingerUp(event) && !IsFingerMotion(event)) {
		return;
	}

	SimulateMouseMovement(event);

	// A touch on or next to a virtual button is aimed at the button, not at the game world or at
	// the panel buttons drawn underneath the gamepad. A press that started elsewhere keeps its
	// gesture, so the finger can still be lifted over the gamepad.
	if (!playfieldPress.active && VirtualGamepadState.isOverButtons(TouchPosition(event)))
		return;

	if (HandlePlayfieldTouch(event))
		return;

	if (HandleGameMenuInteraction(event))
		return;

	if (HandleStoreInteraction(event))
		return;

	if (HandleBeltInteraction(event))
		return;

	if (HandleInventoryInteraction(event))
		return;

	if (HandleSpeedBookInteraction(event))
		return;

	HandleSpellBookInteraction(event);
	HandleBottomPanelInteraction(event);
	HandleCharacterPanelInteraction(event);
	HandleStashPanelInteraction(event);
}

void DeactivateTouchEventHandlers()
{
	SDL_Event event;
	event.type = GetDeactivateEventType();
	HandleTouchEvent(event);
}

bool VirtualGamepadEventHandler::Handle(const SDL_Event &event)
{
	if (!IsDeactivateEvent(event)) {
		if (!VirtualGamepadState.isActive || (!IsFingerDown(event) && !IsFingerUp(event) && !IsFingerMotion(event))) {
			VirtualGamepadState.primaryActionButton.didStateChange = false;
			VirtualGamepadState.secondaryActionButton.didStateChange = false;
			VirtualGamepadState.spellActionButton.didStateChange = false;
			VirtualGamepadState.cancelButton.didStateChange = false;
			return false;
		}
	}

	if (charMenuButtonEventHandler.Handle(event))
		return true;

	if (questsMenuButtonEventHandler.Handle(event))
		return true;

	if (inventoryMenuButtonEventHandler.Handle(event))
		return true;

	if (mapMenuButtonEventHandler.Handle(event))
		return true;

	if (directionPadEventHandler.Handle(event))
		return true;

	if (leveltype != DTYPE_TOWN && standButtonEventHandler.Handle(event))
		return true;

	if (primaryActionButtonEventHandler.Handle(event))
		return true;

	if (secondaryActionButtonEventHandler.Handle(event))
		return true;

	if (spellActionButtonEventHandler.Handle(event))
		return true;

	if (cancelButtonEventHandler.Handle(event))
		return true;

	if (healthButtonEventHandler.Handle(event))
		return true;

	if (manaButtonEventHandler.Handle(event))
		return true;

	return false;
}

bool VirtualDirectionPadEventHandler::Handle(const SDL_Event &event)
{
	if (IsDeactivateEvent(event)) {
		isActive = false;
		return false;
	}

	if (IsFingerDown(event)) return HandleFingerDown(event.tfinger);
	if (IsFingerUp(event)) return HandleFingerUp(event.tfinger);
	if (IsFingerMotion(event)) return HandleFingerMotion(event.tfinger);
	return false;
}

bool VirtualDirectionPadEventHandler::HandleFingerDown(const SDL_TouchFingerEvent &event)
{
	if (isActive)
		return false;

	const float x = event.x;
	const float y = event.y;

	const Point touchCoordinates = ScaleToScreenCoordinates(x, y);
	if (!virtualDirectionPad->area.contains(touchCoordinates))
		return false;

	virtualDirectionPad->UpdatePosition(touchCoordinates);
	activeFinger = FingerId(event);
	isActive = true;
	return true;
}

bool VirtualDirectionPadEventHandler::HandleFingerUp(const SDL_TouchFingerEvent &event)
{
	if (!isActive || FingerId(event) != activeFinger)
		return false;

	const Point position = virtualDirectionPad->area.position;
	virtualDirectionPad->UpdatePosition(position);
	isActive = false;
	return true;
}

bool VirtualDirectionPadEventHandler::HandleFingerMotion(const SDL_TouchFingerEvent &event)
{
	if (!isActive || FingerId(event) != activeFinger)
		return false;

	const float x = event.x;
	const float y = event.y;

	const Point touchCoordinates = ScaleToScreenCoordinates(x, y);
	virtualDirectionPad->UpdatePosition(touchCoordinates);
	return true;
}

bool VirtualButtonEventHandler::Handle(const SDL_Event &event)
{
	if (IsDeactivateEvent(event)) {
		isActive = false;
		return false;
	}

	if (!virtualButton->isUsable()) {
		virtualButton->didStateChange = virtualButton->isHeld;
		virtualButton->isHeld = false;
		return false;
	}

	virtualButton->didStateChange = false;

	if (IsFingerDown(event)) return HandleFingerDown(event.tfinger);
	if (IsFingerUp(event)) return HandleFingerUp(event.tfinger);
	if (IsFingerMotion(event)) return HandleFingerMotion(event.tfinger);
	return false;
}

bool VirtualButtonEventHandler::HandleFingerDown(const SDL_TouchFingerEvent &event)
{
	if (isActive)
		return false;

	const float x = event.x;
	const float y = event.y;

	const Point touchCoordinates = ScaleToScreenCoordinates(x, y);
	if (!virtualButton->contains(touchCoordinates))
		return false;

	if (toggles)
		virtualButton->isHeld = !virtualButton->isHeld;
	else
		virtualButton->isHeld = true;

	virtualButton->didStateChange = true;
	activeFinger = FingerId(event);
	isActive = true;
	return true;
}

bool VirtualButtonEventHandler::HandleFingerUp(const SDL_TouchFingerEvent &event)
{
	if (!isActive || FingerId(event) != activeFinger)
		return false;

	if (!toggles) {
		if (virtualButton->isHeld)
			virtualButton->didStateChange = true;
		virtualButton->isHeld = false;
	}

	isActive = false;
	return true;
}

bool VirtualButtonEventHandler::HandleFingerMotion(const SDL_TouchFingerEvent &event)
{
	if (!isActive || FingerId(event) != activeFinger)
		return false;

	if (toggles)
		return true;

	const float x = event.x;
	const float y = event.y;
	const Point touchCoordinates = ScaleToScreenCoordinates(x, y);

	const bool wasHeld = virtualButton->isHeld;
	virtualButton->isHeld = virtualButton->contains(touchCoordinates);
	virtualButton->didStateChange = virtualButton->isHeld != wasHeld;

	return true;
}

} // namespace devilution
