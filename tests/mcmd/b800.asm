; writes straight into CGA memory at B800, row 22, and reads it back
%include "common.inc"
main:   mov ax, 0B800h
        mov es, ax
        mov di, 22 * 160 + 40 * 2
        mov si, txt
        mov ah, 1Eh             ; yellow on blue
.w:     lodsb
        or al, al
        jz .chk
        stosw
        jmp .w
.chk:   cmp byte [es:22 * 160 + 40 * 2], 'D'
        jne .bad
        cmp byte [es:22 * 160 + 40 * 2 + 1], 1Eh
        jne .bad
        mov dx, ok
        call puts
        jmp exit
.bad:   mov dx, bad
        call puts
        jmp exit
txt     db 'DIRECT-B800', 0
ok      db 'B800 READBACK OK', 13, 10, '$'
bad     db 'B800 READBACK BAD', 13, 10, '$'
