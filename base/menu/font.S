#ifdef __APPLE__
.const_data
.globl _menu_font
.p2align 4
_menu_font:
#else
.section .rodata.menu_font, "a"
.globl menu_font
.hidden menu_font
.p2align 4
menu_font:
#endif
.incbin "roboto/Roboto-Medium.ttf"
