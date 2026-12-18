# Time zones (v42)

The hardware clock (CMOS RTC, `SYS_RTC`) and every file time stamp stay in **UTC**. The desktop adds a fixed offset when it
*shows* a time:

* the taskbar clock, the clock widget, the calendar and Settings -> Date & time (`time_refresh` converts the RTC reading
  with `tz_civil`, so the date rolls over at local midnight and the calendar follows);
* file times in the File Manager (Created / Modified columns, Properties) and in the terminal's `lsl` (`tz_file_time`).

Sorting, the Recent library and everything stored on disk are unaffected.

## The setting
`tz_offset_min` in `/ycfs/yos.conf`: minutes, -720 .. 840 (UTC-12:00 .. UTC+14:00). Missing, unreadable or out of range
means UTC. Settings -> Date & time -> **Time zone** steps through the 38 offsets real places use (`tz_table` in
`user/src/tzone.h`: whole hours plus the :30 / :45 zones, with example places, e.g. UTC+02:00 = Cairo, Athens,
Johannesburg). A value edited by hand that is not in the list is shown as it is ("Custom offset") and + / - go to the
nearest listed offset. A choice is saved at once and the clock is re-read on the next frame.

## Daylight saving
There is no rule table. In summer choose the next offset up (e.g. Cairo: UTC+02:00 -> UTC+03:00) and back in winter.

## Code and tests
* `user/src/tzone.h` - pure: `tz_table`, `tz_step`, `tz_can_step`, `tz_label`, `tz_where`, `tz_clamp`, `tz_shift`,
  `tz_civil` (UTC civil time -> local civil time through `fst_from_civil` / `fst_to_civil`). `tests/host/tzone_test.c`
  (48 checks, a 40000-case property test, and a 3000-line dump the suite compares with Python's `datetime`).
* `tests/host/tz_ui_test.c` - the real `desktop.c`: the clock arithmetic including date roll-over, the `yos.conf` key,
  the picker (pixels, saving, greyed ends, unlisted offsets, narrowest window) and the File Manager's times.
* Not done: setting the clock itself (needs an RTC-write system call) and automatic time (needs the network stack).
