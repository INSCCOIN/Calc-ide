; BIOS calls: INT 10h teletype and cursor, INT 11h, 12h, 1Ah, 16h
%include "common.inc"
main:   mov si, msg
.t:     lodsb
        or al, al
        jz .done
        mov ah, 0Eh
        mov bx, 7
        int 10h
        jmp .t
.done:  mov ah, 3
        xor bh, bh
        int 10h                 ; DL = column after "BIOS TTY"
        mov al, dl
        xor ah, ah
        push ax
        mov dx, s_col
        call puts
        pop ax
        call putnum
        call crlf
        int 12h
        push ax
        mov dx, s_mem
        call puts
        pop ax
        call putnum
        call crlf
        int 11h
        and ax, 30h
        push ax
        mov dx, s_eq
        call puts
        pop ax
        call putnum
        call crlf
        mov ah, 4
        int 1Ah                 ; CH:CL century/year in BCD
        push cx
        mov dx, s_year
        call puts
        pop cx
        mov al, ch
        call bcd2
        mov al, cl
        call bcd2
        call crlf
        mov ah, 2
        int 16h                 ; shift flags: none held
        mov dx, s_kb_ok
        or al, al
        jz .k
        mov dx, s_kb_bad
.k:     call puts
        jmp exit
bcd2:   push ax
        shr al, 4
        add al, '0'
        mov dl, al
        mov ah, 2
        int 21h
        pop ax
        and al, 0Fh
        add al, '0'
        mov dl, al
        mov ah, 2
        int 21h
        ret
msg     db 'BIOS TTY', 0
s_col   db ' col=$'
s_mem   db 'INT12=$'
s_eq    db 'VIDEO=$'
s_year  db 'YEAR=$'
s_kb_ok db 'KBD FLAGS OK', 13, 10, '$'
s_kb_bad db 'KBD FLAGS BAD', 13, 10, '$'
