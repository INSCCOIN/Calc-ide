; MCMD.COM - talks to MCMD, the PicoCalc's DOS environment.
;   MCMD [STATUS]   PSRAM, memory, drive C: and display (as `mcmd status`)
;   MCMD EXIT       save C: to its SD folder and go back to Calc-IDE
;   MCMD 40 | 80    40 or 80 column text
;   MCMD NARROW     80 columns in the narrow 4-pixel font
;   MCMD PAN        80 columns as a 40-column window that pans
; It reaches the emulator through INT E0h, which only MCMD's BIOS has.
; Build: nasm -f bin -o MCMD.COM MCMD.ASM
        cpu 8086
        org 100h

start:  push es
        xor ax, ax
        mov es, ax
        cmp word [es:0E0h*4+2], 0F000h    ; MCMD's BIOS segment?
        pop es
        jne not_mcmd
        xor ax, ax
        int 0E0h
        cmp ax, 4D43h                     ; 'MC'
        jne not_mcmd

        mov si, 81h
.skip:  lodsb
        cmp al, ' '
        je .skip
        cmp al, 9
        je .skip
        dec si
        cmp al, 0Dh
        je status
        mov di, w_status
        call match
        jc status
        mov di, w_exit
        call match
        jc do_exit
        mov di, w_40
        call match
        jc do_40
        mov di, w_80
        call match
        jc do_80
        mov di, w_narrow
        call match
        jc do_narrow
        mov di, w_pan
        call match
        jc do_pan
        mov dx, usage
        jmp print_quit

status: mov bx, [2]                       ; top of memory from the PSP
        mov ax, cs
        sub bx, ax                        ; paragraphs a program can have
        mov ah, 1
        mov di, buf
        push ds
        pop es
        mov cx, 1500
        int 0E0h
        mov dx, buf
        jmp print_quit

do_exit: mov ah, 2
        int 0E0h
        mov ax, 4C00h
        int 21h

do_40:  mov ax, 0001h
        int 10h
        jmp quit
do_80:  mov ax, 0003h
        int 10h
        jmp quit
do_narrow:
        mov ax, 0400h
        int 0E0h
        jmp quit
do_pan: mov ax, 0401h
        int 0E0h
        jmp quit

not_mcmd:
        mov dx, notmsg
print_quit:
        mov ah, 9
        int 21h
quit:   mov ax, 4C00h
        int 21h

; CF=1 if the word at SI (ended by a space, Tab or CR) is the one at DI
match:  push si
.next:  mov al, [si]
        cmp al, 'a'
        jb .up
        cmp al, 'z'
        ja .up
        sub al, 20h
.up:    mov ah, [di]
        or ah, ah
        jz .end
        cmp al, ah
        jne .no
        inc si
        inc di
        jmp .next
.end:   cmp al, ' '
        je .yes
        cmp al, 9
        je .yes
        cmp al, 0Dh
        je .yes
.no:    pop si
        clc
        ret
.yes:   pop si
        stc
        ret

w_status db 'STATUS', 0
w_exit   db 'EXIT', 0
w_40     db '40', 0
w_80     db '80', 0
w_narrow db 'NARROW', 0
w_pan    db 'PAN', 0
notmsg   db 'MCMD.COM only runs inside MCMD on the PicoCalc.', 13, 10, '$'
usage    db 'MCMD [STATUS]  PSRAM, memory, drive and display', 13, 10
         db 'MCMD EXIT      save C: and go back to Calc-IDE', 13, 10
         db 'MCMD 40 | 80   40 or 80 column text', 13, 10
         db 'MCMD NARROW    80 columns in the narrow font', 13, 10
         db 'MCMD PAN       80 columns in a 40-column window', 13, 10, '$'
buf:
