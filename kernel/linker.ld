OUTPUT_FORMAT(elf64-x86-64)
OUTPUT_ARCH(i386:x86-64)
ENTRY(_start)

SECTIONS {
    . = 1M;

    /* Multiboot2 header MUST be first and within first 32KB */
    .multiboot2 : {
        KEEP(*(.multiboot2))
    }

    .text ALIGN(4K) : {
        _text_start = .;
        *(.text*)
        _text_end = .;
    }

    .rodata ALIGN(4K) : {
        *(.rodata*)
    }

    .data ALIGN(4K) : {
        *(.data*)
    }

    .bss ALIGN(4K) : {
        _bss_start = .;
        *(COMMON)
        *(.bss*)
        _bss_end = .;
    }

    .initrd ALIGN(4K) : {
        _initrd_start = .;
        *(.initrd)
        _initrd_end = .;
    }

    _kernel_end = .;
}

/* An old program (mpy) is still linked at 4 MB and its address space maps it there, over the kernel's identity mapping: a kernel variable there
 * would silently be the program's memory. (The initrd after the variables is only read on the kernel's own tables.)
 * Large buffers come from the kernel heap. */
ASSERT(_bss_end <= 0x400000, "kernel variables reach past 4 MB: allocate the large one with kmalloc")
