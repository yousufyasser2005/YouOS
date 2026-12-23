# Text fields in File Manager dialogs (v43)

Rename, New Folder and Properties (owner, permissions) used to append and backspace by hand. They are now `LineEdit`s
(`user/src/lineedit.h`), the same engine as the File Manager search box, the Settings search and Notepad's Open/Save name box.

## What works
* Left / Right, Home / End, Delete, Backspace; Ctrl+Left / Ctrl+Right jump by word; Shift extends the selection.
* Ctrl+A, Ctrl+C, Ctrl+X, Ctrl+V with the system clipboard (pasted text keeps only printable ASCII; Ctrl+V did nothing in a dialog before).
* Click in a field to place the cursor (nearest character boundary). Shift+click and drag-select are not there yet.
* Long text scrolls so the cursor stays in the last column (a name box shows 37 columns, the limit is 38 characters).
* Limits (unchanged): file / folder name 38 characters, owner 31, permissions 3. **Permissions accept the digits 0-7 only**:
  a refused key or paste leaves the text and its selection alone.
* Enter (also CR) and the button share one commit (`fm_dlg_commit`); Ctrl+Enter does nothing. A refusal keeps the dialog
  open with the reason ("Name exists or invalid", "Folder already exists"); the next edit clears it.
* Only the focused field has the accent outline in Properties; the single field of Rename / New Folder always has it.

* Rename and New Folder are 120 px high (`FM_NAME_DLG_H`): label, field, button, then one line of error text under the button, all inside the border (v44; the text used to hang 4 px over the bottom edge).

## Code
* `lineedit.h`: `le_insert_f` / `le_paste_f` / `le_key_f` take an optional filter `int (*accept)(char)` (0 = printable ASCII;
  `le_insert` / `le_paste` / `le_key` are unchanged wrappers); `le_first(e, maxc)` and `le_col_at(e, rel_px, maxc)` are the
  numbers drawing and clicking share. Rule: if nothing in the input is acceptable the field is not touched (typing a refused
  character over a selection used to be able to delete it).
* `desktop.c`: `fm_dlg_les[]` / `fm_prop_les[]` (LineEdits beside the FMState buffers, re-bound with `le_init` whenever a dialog
  opens), `fld_draw`, `fld_click`, `fm_dlg_key` (main loop calls it with and without Ctrl), `fm_dlg_commit`.
* Tests: `tests/host/lineedit_test.c` (41 checks), `tests/host/fld_ui_test.c` (the real desktop.c, 117 checks incl. pixels),
  four wiring checks in `run_host_tests.sh`.

## Right-click menu and clipboard history (v45)
* Right-click on a field (Rename / New Folder name box, Properties owner or permissions box) opens a small menu: **Cut, Copy,
  Paste, Clipboard History | Select All** (`CMK_FIELD` in `ctxmenu.h`; no Undo/Redo - a field keeps no edit history). Entries that
  cannot do anything now are dimmed: Cut/Copy need a selection, Paste needs text on the clipboard, Select All needs text,
  History needs entries. In Properties the right-click also moves the focus to that box.
* Paste through the menu obeys the field's rules (permissions: octal digits only, 3 characters).
* **Clipboard History** (the menu entry, or Ctrl+Shift+H while the dialog is focused) opens the history panel; picking an
  entry makes it the clipboard and pastes it into the focused field (the owner or permissions box in Properties). With the
  Delete confirmation or no dialog open the panel only copies, as before.
* The menu closes when its dialog does (`tmenu_validate`). A right-click that is not on a field behaves as before.
* Code: `fm_dlg_field_at` (which box is under the pointer), `fm_dlg_le_of`, the `CMK_FIELD` branches of `tmenu_open_for` /
  `tmenu_do` / `tmenu_validate`, and the `WIN_FILES` branches of `cbp_open_panel` / `cbp_pick`. The main loop tries
  `tmenu_open_for` just before `fm_rclick` (one wiring check). Tests: `ctxmenu_test.c` (67), `fld_ui_test.c` (152 with v46).

## Polish (v46)
* **Rename** opens with the current name filled in and all selected: typing replaces it, End / arrows let you edit it.
  Enter or the button on an unchanged name just closes the dialog (no rename is asked of the disk).
* **Esc** closes Rename, New Folder or Properties without doing anything (the Delete confirmation is unchanged; Ctrl+Esc is not Esc).
* **Tab / Shift+Tab** in Properties switches between the owner and permissions boxes and selects the text of the box it lands on.
  In Rename / New Folder Tab does nothing.
* **Mouse drag** in a field selects text: press places the cursor (and the anchor), the selection follows the pointer in x
  while the button is down (the pointer may leave the box vertically; beyond the end it selects to the end). The drag ends with
  the button, or when the dialog closes / is no longer Properties. Code: `fld_press` (starts it), `fld_drag_frame` (once per frame,
  in the main loop right after the menu hover update).

## Not done
Shift+click (the desktop learns about Shift only from key events, not at a click: it needs a modifier-state source from the kernel),
double-click to select a word, the lock-screen / account / youdo password boxes (still append-only `text_input_key`).

Since v52 Shift+click extends the selection here, in the File Manager and Settings search boxes and in Notepad
(the held keys come from `SYS_MODS`).
