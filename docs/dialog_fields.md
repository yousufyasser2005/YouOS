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
* Tests: `tests/host/lineedit_test.c` (41 checks), `tests/host/fld_ui_test.c` (the real desktop.c, 69 checks incl. pixels),
  four wiring checks in `run_host_tests.sh`.

## Not done
Right-click menu and clipboard-history paste in these fields (Notepad has both), shift-click / drag selection, Tab between the
two Properties fields, Esc to cancel a dialog, pre-filling Rename with the current name, the lock-screen / account / youdo password boxes
(still append-only `text_input_key`).
