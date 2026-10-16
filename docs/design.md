# Design

UI and UX do / don't for this product.

## Do
- Draw panels as smoky glass: the world behind is blurred, then tinted `#1A1F27` at 42%, with a faint white top-left and dark bottom-right edge (the ModularUI 2 bevel, softened). Text is white with a soft dark shadow so it reads over any terrain: every screen takes it from the theme's text styles (`FVoxelTheme::TitleText`, `BodyText`, `SmallText`), never by hand.
- Draw item slots as darker glass sunk into the panel (black at 28%, a dark top-left and faint white bottom-right edge), the item's icon inside, and its count in the bottom-right corner when above 1.
- Keep every color, size and font in the one UI theme (`FVoxelTheme`). Machine screens reuse it and the shared widgets.
- Highlight the slot under the pointer with a half-transparent white overlay. Its tooltip is a small pane of glass with raised edges (`#1A1F27` at 92%, as a tooltip draws in its own window with nothing to blur), never Slate's grey default: the item's name, its kind, stack size and how many the player carries, and the keys that work on it (R Recipes, U Uses, A Bookmark); an empty slot shows none.
- Do the obvious move on one click: a worn item goes to the backpack, a wearable item in the backpack is put on (swapping with what was worn).
- Move a stack anywhere by dragging it onto another slot (backpack, belt, equipment, crafting grid): its icon and count follow the pointer, the slot it left dims, and the slot under it highlights; the server moves, merges or swaps, and both slots change when it answers. A right click splits a stack in two; 1 to 9 while pointing at a slot send its stack to that belt slot (swapping with what is there). A click still does the quick move.
- Show an empty equipment slot's name (Shirt, Pants, Shoes), so the player knows what goes there.
- Open a screen centered over the game with the pointer shown; the key that opened it, or Esc, closes it.
- Lay the inventory (Tab) out in three parts (the HUD's hotbar and craft strip hide meanwhile). Middle, centered on the screen both ways: Crafting above Backpack and belt, with the Queue panel beside them, just as tall. Left, top to bottom, inside the side margin: room for a world strip, the player's picture large with no panel (drag to turn), room for stat bars, and the Equipment panel on the bottom edge, its slots in the player file's order wrapping at its width, with room kept for four rows so it does not grow. Right: the JEI panel, 9 items wide, flush against the screen's right edge from top to bottom.
- Title the belt "Belt", show each belt slot's key (1 to 9) small and faint in its top-left corner, and frame the slot in hand in white like the HUD's hotbar.
- Craft Minecraft's way: the 3x3 grid, an arrow and a big output (empty when nothing matches), with the keys under it: a click crafts once, Shift+click as many as the grid allows. The Queue panel lists every queued craft (its item, name and how many it still makes, a cancel button; the first with its progress bar), and says so in one faint line when empty. Closing the inventory empties the grid into the backpack.
- Give the JEI panel the tabs All, Bookmarks (a recipe shows its result with a star) and History (the last 50 items looked up, kept on this computer), a search (`@blocks` or `@items` keep one kind), rows filling its height, and pages.
- R on any item under the pointer (list, slots, grid, bookmarks, a recipe's items) shows its recipes in the right panel, U its uses, A bookmarks it.
- Show recipes one at a time in the right panel, like JEI: Back (the search kept), the item, Recipes (R) and Uses (U) with counts; the 3x3 pattern (red where the player, grid included, is short) and the result; "By hand · 1 s · shaped" or "any arrangement"; "+ Put in grid" (Shift: as many sets as carried) and "Bookmark recipe"; a pager.
- Show the craft being made in a strip above the HUD's hotbar, with its progress and a button to cancel it.
- Show a refused request (backpack full) as one short red line above the Crafting panel.
- Keep the hotbar (9 slots, the one in hand framed in white) and a small aiming cross on screen while playing; hide the cross while a screen is open.
- Open the chat with T or Enter, and with / already typed for a command; Enter sends and closes it, Esc closes it without sending.
- Keep the chat in one fixed glass rectangle in the bottom-left corner, open or closed. Each line shows the speaker's head (drawn from what they wear) and their name in the theme's name color, then the message; a command's answer has no head and reads faint, a refusal reads red. Closed, new lines fade after a few seconds with the glass; open, the whole history scrolls above the text box.
- While the player waits for the ground under them (after a `/tp`, or coming back to land not loaded yet), say "Loading the land here..." in the middle of the screen on glass; after 10 seconds, also ask whether the world generator (`worldgen --follow`) runs.
- In creative, a click on the item list puts a full stack in the hotbar slot in hand; in survival it shows the item's recipes.
- Cover the window only during the first world load: the theme's panel on a dark backdrop, saying what is happening (connecting, loading with a progress bar, or why it is stuck), fading out once the player stands at spawn.

## Don't
- Move an item on screen before the server has moved it. Slots show the server's state.
- Add a second palette or per-screen colors.
- Make drag and drop the only way to do the main action.
- Pause the game or hide the world behind a screen.
- Add an item details panel or a separate crafting tab: the tooltip and the right panel do that job.
