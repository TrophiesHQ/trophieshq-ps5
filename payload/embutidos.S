/* Ficheiros que vao dentro do instalar-conquistas.elf (compilados antes: ver o Makefile). */
    .section .rodata
    .balign 16
    .global emb_vigia, emb_vigia_fim
emb_vigia:
    .incbin "vigia-conquistas.elf"
emb_vigia_fim:
    .balign 16
    .global emb_arranque, emb_arranque_fim
emb_arranque:
    .incbin "arranque-conquistas.elf"
emb_arranque_fim:
    .balign 16
    .global emb_app, emb_app_fim
emb_app:
    .incbin "../app-ps5/conquistas.elf"
emb_app_fim:
    .balign 16
    .global emb_icone, emb_icone_fim
emb_icone:
    .incbin "../app-ps5/icon0.png"
emb_icone_fim:
    .section .note.GNU-stack,"",@progbits
