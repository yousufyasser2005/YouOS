# Physical memory layout at boot (v33)

GRUB loads the kernel image at 1 MB. The image is, in order: code, read-only data (the embedded desktop is here),
data, `.bss` (about 2.5 MB of static buffers: disk, journal, recovery, audio ...) and last the `.initrd`. The linker
script marks its end with `_kernel_end`. GRUB then puts its **multiboot2 information block** (memory map, framebuffer,
module list ...) and any boot modules in the free memory after the image.

## The bug v33 fixes (a black screen on boot)
The physical memory manager used to assume that the kernel, its bitmap and GRUB's block all fit in the first 6 MB, and it
kept its page bitmap at a fixed physical address, 5 MB. The image grew with every feature, until its end and GRUB's block
sat right at that line. Memory set-up then overwrote the tail of GRUB's block, and the framebuffer tag, which is read
from that block after the memory manager has run, was gone. No framebuffer: the desktop cannot start, and the screen stays
black while the text only appears on the serial line.

## What it does now (kernel/mm/pmm.c)
* The bitmap is an ordinary static array in the kernel's `.bss`. No fixed address to collide with.
* `pmm_init` reserves everything below the **largest** of: 6 MB (a floor, early structures live there), the end of the
  kernel image (`_kernel_end`), the end of GRUB's information block, and the end of every boot module, rounded up to a
  page. Nothing below it is ever allocated or freed.
* The boot log prints the numbers: `reserved up to N KB (kernel image ends at N KB, boot info at A-B KB)`, and a yellow
  warning if the bootloader gave no framebuffer at all.

## How to read the boot line
`kernel image ends at` is the real size of the image: when it approaches the boot info address or 6 MB, memory is getting
tight and the reservation grows with it automatically. The allocator hands out pages from the reserved end upwards, so a
bigger kernel simply leaves fewer free pages (the `PMM initialized` line shows how many).

Tested in `tests/host/pmm_test.c` with a fake machine: kernels of different sizes, GRUB's block straddling 5 MB or placed
at 16 MB, boot modules, and every allocatable page checked against the reserved ranges.
