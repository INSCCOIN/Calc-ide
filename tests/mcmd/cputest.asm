; 8086 and 80186 instructions with known answers
%include "common.inc"
%macro expect 2
        cmp %1, %2
        je %%ok
        mov ax, __LINE__
        jmp fail
%%ok:
%endmacro
main:   mov ax, 1234h
        mov bx, 0ABCDh
        pusha
        xor ax, ax
        xor bx, bx
        popa
        expect ax, 1234h
        expect bx, 0ABCDh
        mov ax, 300
        imul cx, ax, -7         ; 186: IMUL r, rm, imm
        expect cx, -2100
        mov dx, 1
        shl dx, 5               ; 186: shift by an immediate
        expect dx, 32
        push 4321h              ; 186: PUSH imm
        pop ax
        expect ax, 4321h
        enter 4, 0
        mov word [bp-2], 77
        mov ax, [bp-2]
        leave
        expect ax, 77
        mov ax, 1000
        mov bl, 7
        div bl                  ; AL = 142, AH = 6
        expect al, 142
        expect ah, 6
        mov ax, -100
        cwd
        mov bx, 7
        idiv bx
        expect ax, -14
        expect dx, -2
        mov al, 19h
        add al, 28h
        daa
        expect al, 47h
        mov ax, 0FFFFh
        mov bx, 0FFFFh
        mul bx
        expect dx, 0FFFEh
        expect ax, 1
        mov al, 81h
        sar al, 1
        expect al, 0C0h
        mov ax, 8000h
        rcl ax, 1
        jnc .f1
        expect ax, 0
        mov cl, 4
        mov ax, 0F00Fh
        rol ax, cl
        expect ax, 000FFh
        mov si, src
        mov di, dst
        push ds
        pop es
        mov cx, 5
        cld
        rep movsb
        mov si, src
        mov di, dst
        mov cx, 5
        repe cmpsb
        expect cx, 0
        mov al, 'x'
        mov di, src
        mov cx, 5
        repne scasb
        expect cx, 1
        mov dx, ok
        call puts
        jmp exit
.f1:    mov ax, 999
fail:   push ax
        mov dx, bad
        call puts
        pop ax
        call putnum
        call crlf
        jmp exit
src     db 'abcx', 0
dst     db 0, 0, 0, 0, 0
ok      db 'CPU OK', 13, 10, '$'
bad     db 'CPU FAIL at line $'
