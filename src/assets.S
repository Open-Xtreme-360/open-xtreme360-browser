/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Files inside the program: the letters (SIL Open Font License, assets/OFL.txt) and who signs the safe sites. */
	.section .rodata
	.macro asset name, file
	.balign 16
	.global asset_\name
asset_\name:
	.incbin "\file"
	.global asset_\name\()_end
asset_\name\()_end:
	.byte 0
	.endm
	asset regular, "assets/NotoSans-Regular.ttf"
	asset bold, "assets/NotoSans-Bold.ttf"
	asset authorities, "third_party/mbedtls-xenon/programs/xsdk/cacert.pem"
#ifdef __ELF__
#ifdef __x86_64__
	.section .note.GNU-stack,"",@progbits
#endif
#endif
