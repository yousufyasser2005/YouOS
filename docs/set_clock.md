# Setting the clock by hand (v50)

Settings -> Date & time -> Set date and time -> Change... edits local time (year 2001-2098, seconds become 0).
`user/src/clockset.h` takes the time-zone offset off, `SYS_RTCSET` (66) passes UTC to `rtc_write()`
(`kernel/drivers/rtc.c`), which holds the clock (register B SET bit) while it writes, in the format register B selects.
The kernel logs `[rtc] clock set to YYYY-MM-DD HH:MM UTC` on the serial line.

QEMU builds its clock from the host's each time it starts, so a change is lost when QEMU is closed.
File time stamps made after the change use the new time; older ones are not touched.
