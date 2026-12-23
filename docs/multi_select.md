# File Manager multi-select (v51)

Ctrl+click toggles an item, Shift+click selects a range (Ctrl+Shift adds it), Shift+arrows extend, Ctrl+A selects
all, Esc or a plain click goes back to one. Delete, Copy, Cut and Paste act on the whole selection; Open, Rename,
Properties and "Set as wallpaper" need a single item. The picture chooser stays single-select.

Clicks learn the held keys from `SYS_MODS` (67). The set (`user/src/msel.h`) holds hashes of full paths.

A selection is worked through by `fm_queue_pump()`: runs of up to 32 files are deleted with one `SYS_UNLINKV`; each
folder delete and each copy is a normal transfer job, one after another. Cancel or a failure drops the rest; what was
already done stays done. A move (cut + paste) is one rename per item; those that cannot move are reported.
There is no rubber-band selection and no drag and drop.
