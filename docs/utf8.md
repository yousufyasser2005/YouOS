# UTF-8 and Arabic

Plan (approved): 1 UTF-8 base, 2 Arabic display, 3 Arabic typing (Arabic 101, Alt+Shift), 4 Arabic editing.
Terminals, shell and kernel console stay ASCII; user names and passwords too. No translated or mirrored interface.

## Stage 1 (v54)
* `user/src/utf8.h`: a character is one code point in one 8 px cell. A byte that is not valid UTF-8 is a character of
  its own and is never rewritten. Positions stay byte offsets, always on a character boundary.
* Text fields, Notepad, word wrap, previews and every place that cuts a name work in characters.
* The font is still ASCII: anything else is drawn as a box. Terminals draw one cell per byte, as before.
* Keyboards still type ASCII only; non-ASCII text arrives by paste or in files.

## Stage 2 (next)
GNU Unifont 8x16 joined forms (SIL OFL / GPL notice to be added), shaping and a subset of the bidirectional algorithm
at drawing time only. Harakat drawn over the preceding letter.

## Limits
* File listings carry 31 bytes of a name (about 15 Arabic letters); a longer name is cut and cannot be opened.
