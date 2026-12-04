; helpers for the MCMD test programs (nasm -f bin)
        cpu 186
        org 100h
        jmp main
; print the $-string at DX
puts:   mov ah, 9
        int 21h
        ret
; print AX in decimal
putnum: push ax
        push bx
        push cx
        push dx
        mov bx, 10
        xor cx, cx
.d:     xor dx, dx
        div bx
        push dx
        inc cx
        or ax, ax
        jnz .d
.p:     pop dx
        add dl, '0'
        mov ah, 2
        int 21h
        loop .p
        pop dx
        pop cx
        pop bx
        pop ax
        ret
crlf:   mov dx, nl
        jmp puts
nl      db 13, 10, '$'
exit:   mov ax, 4C00h
        int 21h
