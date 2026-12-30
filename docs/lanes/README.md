# Two lanes, one tree

* **System lane** (account `yousuf`) and **Apps lane** (account `me`). The chats cannot see each other:
  pushed commits and this folder are the only shared memory.
* At the start of a chat, read the other lane's status and requests files.
* Never do the other lane's work, not even a small fix. Ask for it in your own `*-requests.md`.
* Status files are newest first. `VERSION` stays at v60; patches are S1, S2... and A1, A2...
* One patch at a time: apply, test, push, then the next. Deliver a patch against `origin/main`, never a tar.

## Who owns which files
| System lane | Apps lane |
|---|---|
| `kernel/`, `include/`, `user/lib/`, `user/libc/`, `tools/` (except `checks.d/apps.sh`), meson, Makefiles, `rebuild.sh`, `tests/host/run_host_tests.sh`, `run.d/lib.sh` | `user/src/apps/`, `user/src/media/`, `user/src/browser/` |
| `tests/host/run.d/system-*.sh` and `desktop-*.sh`, `tools/checks.d/system.sh` | `tests/host/run.d/apps-*.sh`, `tools/checks.d/apps.sh`, `tests/host/media/` |
| `user/src/desktop.c` (compositor, windows, taskbar, login, terminal, menus) and the headers not listed opposite | these headers in `user/src/`: notepad, textedit, txarena, npcore, fmview, fmsort, fmsearch, fmtsize, libclass, libindex, fs_tree, xfer_proto, foldersize, dircache, thumbs, msel, chooser, setview, clockset, tzone, inflate, png_decoder, jpeg_decoder, mjpeg_container; and `copyd.c` |

The files in `user/src/apps/` are pieces of `desktop.c`, included at the place they were cut from: one
translation unit, so order matters and `static` names are shared. A new include there is written as
`#include "apps/name.h"` alone on its line (the tests expand those lines).

## Tests
`bash tests/host/run_host_tests.sh system`, `... desktop`, `... apps`, or no argument for all three.
