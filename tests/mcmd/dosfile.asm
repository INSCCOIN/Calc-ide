; DOS file calls: create, write, close, open, read, compare, delete; date
%include "common.inc"
main:   mov ah, 3Ch
        xor cx, cx
        mov dx, fname
        int 21h
        jc .bad
        mov bx, ax
        mov ah, 40h
        mov cx, dlen
        mov dx, data
        int 21h
        jc .bad
        mov ah, 3Eh
        int 21h
        mov ax, 3D00h
        mov dx, fname
        int 21h
        jc .bad
        mov bx, ax
        mov ah, 3Fh
        mov cx, 100
        mov dx, buf
        int 21h
        jc .bad
        cmp ax, dlen
        jne .bad
        mov ah, 3Eh
        int 21h
        mov si, data
        mov di, buf
        mov cx, dlen
        push ds
        pop es
        repe cmpsb
        jne .bad
        mov dx, ok
        call puts
        mov ah, 2Ah
        int 21h                 ; CX = year
        push cx
        mov dx, s_year
        call puts
        pop ax
        call putnum
        call crlf
        jmp exit
.bad:   mov dx, bad
        call puts
        jmp exit
fname   db 'DOSTEST.DAT', 0
data    db 'written through INT 21h', 13, 10
dlen    equ $ - data
ok      db 'DOS FILE OK', 13, 10, '$'
bad     db 'DOS FILE BAD', 13, 10, '$'
s_year  db 'DOS YEAR=$'
buf     times 100 db 0
