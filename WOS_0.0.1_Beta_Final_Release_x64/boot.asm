[BITS 16]
[ORG 0x7C00]

boot16:
    cli
    cld
    xor ax, ax
    mov ds, ax
    mov es, ax
    mov ss, ax
    mov sp, 0x7C00
    sti
    mov [boot_drive], dl

    mov ah, 0x02
    mov al, 3
    mov ch, 0
    mov cl, 2
    mov dh, 0
    mov dl, [boot_drive]
    mov bx, 0x7E00
    int 0x13
    jc boot_err
    jmp 0x0000:stage2

boot_err:
    mov si, err_msg
.l: lodsb
    or al, al
    jz .h
    mov ah, 0x0E
    int 0x10
    jmp .l
.h: hlt
    jmp .h

boot_drive db 0
err_msg    db "WOS 0.0.1 Beta Boot Hatasi!", 0

times 510 - ($ - $$) db 0
dw 0xAA55

stage2:
    ; 1. kernel.bin yukle (LBA 4'ten itibaren 240 sektor = 120 KB -> 0x10000..0x2E000)
    mov word [cur_lba], 4
    mov word [rem_sec], 240
    mov word [dst_seg], 0x1000
    mov word [dst_off], 0x0000

.load_loop:
    mov ax, [cur_lba]
    xor dx, dx
    mov bx, 18
    div bx
    mov cl, dl
    inc cl
    xor dx, dx
    mov bx, 2
    div bx
    mov ch, al
    mov dh, dl
    mov dl, [boot_drive]

    mov es, [dst_seg]
    mov bx, [dst_off]
    mov ax, 0x0201
    int 0x13
    jc boot_err

    add word [dst_off], 512
    jnc .no_wrap
    add word [dst_seg], 0x1000
.no_wrap:
    inc word [cur_lba]
    dec word [rem_sec]
    jnz .load_loop

    xor ax, ax
    mov es, ax

    ; 2. A20 Kapisini Ac
    in al, 0x92
    or al, 2
    out 0x92, al

    ; 3. VESA VBE 1024x768x32 (fallback 800x600x32)
    mov word [want_w], 1024
    mov word [want_h], 768
    call find_vbe_mode
    jc .vbe_ok
    mov word [want_w], 800
    mov word [want_h], 600
    call find_vbe_mode
    jnc boot_err

.vbe_ok:
    cli
    lgdt [gdt_desc]
    mov eax, cr0
    or eax, 1
    mov cr0, eax
    jmp 0x08:pm32

find_vbe_mode:
    mov dword [0x5000], 'VBE2'
    mov ax, 0x4F00
    mov di, 0x5000
    int 0x10
    cmp ax, 0x004F
    jne .fail
    mov si, [0x5000 + 14]
    mov ax, [0x5000 + 16]
    mov fs, ax
.scan:
    mov cx, [fs:si]
    add si, 2
    cmp cx, 0xFFFF
    je .fail
    push cx
    push si
    mov ax, 0x4F01
    mov di, 0x5200
    int 0x10
    pop si
    pop cx
    cmp ax, 0x004F
    jne .scan
    mov ax, [0x5200]
    and ax, 0x0090
    cmp ax, 0x0090
    jne .scan
    mov ax, [want_w]
    cmp [0x5200 + 18], ax
    jne .scan
    mov ax, [want_h]
    cmp [0x5200 + 20], ax
    jne .scan
    cmp byte [0x5200 + 25], 32
    jne .scan

    mov eax, [0x5200 + 40]
    mov [0x5400], eax
    movzx eax, word [0x5200 + 16]
    mov [0x5404], eax
    mov ax, [want_w]
    mov [0x5408], ax
    mov ax, [want_h]
    mov [0x540A], ax
    mov byte [0x540C], 32

    mov ax, 0x4F02
    mov bx, cx
    or bx, 0x4000
    int 0x10
    stc
    ret
.fail:
    clc
    ret

cur_lba dw 0
rem_sec dw 0
dst_seg dw 0
dst_off dw 0
want_w  dw 0
want_h  dw 0

align 8
gdt_start:
    dq 0x0000000000000000
    dq 0x00CF9A000000FFFF
    dq 0x00CF92000000FFFF
    dq 0x00AF9A000000FFFF
gdt_end:
gdt_desc:
    dw gdt_end - gdt_start - 1
    dd gdt_start

[BITS 32]
pm32:
    mov ax, 0x10
    mov ds, ax
    mov es, ax
    mov ss, ax
    mov esp, 0x90000

    mov edi, 0x70000
    xor eax, eax
    mov ecx, 6144
    rep stosd

    mov dword [0x70000], 0x71003
    mov dword [0x71000], 0x72003
    mov dword [0x71008], 0x73003
    mov dword [0x71010], 0x74003
    mov dword [0x71018], 0x75003

    mov edi, 0x72000
    mov eax, 0x00000083
    mov ecx, 2048
.pt:
    mov [edi], eax
    mov dword [edi + 4], 0
    add eax, 0x00200000
    add edi, 8
    loop .pt

    mov eax, cr4
    or eax, (1 << 5)
    mov cr4, eax
    mov eax, 0x70000
    mov cr3, eax
    mov ecx, 0xC0000080
    rdmsr
    or eax, (1 << 8)
    wrmsr
    mov eax, cr0
    or eax, (1 << 31)
    mov cr0, eax
    jmp 0x18:lm64

[BITS 64]
lm64:
    mov ax, 0x10
    mov ds, ax
    mov es, ax
    mov ss, ax
    mov rsp, 0x90000

    ; SSE / SSE2 Donanimsal Float Etkinlestir
    mov rax, cr0
    and ax, 0xFFFB
    or  ax, 0x0002
    mov cr0, rax
    mov rax, cr4
    or  rax, (1 << 9) | (1 << 10)
    mov cr4, rax

    ; KRITIK: 'call rax' RSP'yi 16n+8 (x86-64 ABI) hizalar -> SSE2 movaps cokmez!
    mov rdi, 0x5400
    mov rax, 0x10000
    call rax
.halt:
    cli
    hlt
    jmp .halt

times 2048 - ($ - $$) db 0
