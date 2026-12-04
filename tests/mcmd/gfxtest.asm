; CGA 320x200 pixels through the BIOS, then back to text mode
%include "common.inc"
main:   mov ax, 0004h
        int 10h
        mov cx, 10
        mov dx, 20
        mov ax, 0C02h           ; colour 2 at (10, 20)
        int 10h
        mov ax, 0B800h
        mov es, ax
        mov byte [es:0], 0E4h   ; pixels 0-3 of line 0: 3 2 1 0
        mov cx, 10
        mov dx, 20
        mov ah, 0Dh
        int 10h
        mov bl, al
        mov cx, 1
        xor dx, dx
        mov ah, 0Dh
        int 10h
        mov bh, al
        mov ax, 0003h
        int 10h
        cmp bx, 0202h           ; (10,20) = 2, (1,0) = 2
        jne .bad
        mov dx, ok
        call puts
        jmp exit
.bad:   mov dx, bad
        call puts
        jmp exit
ok      db 'GFX OK', 13, 10, '$'
bad     db 'GFX BAD', 13, 10, '$'
