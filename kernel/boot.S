/* Start: GRUB hands over in 32-bit mode; from here to 64-bit C. */
.set KBASE, 0xffffffff80000000
.set PHYS, 0xffff800000000000
/* stac/clac: three bytes that do nothing until guard_early fills them in */
.macro SHUT
771: .byte 0x0f, 0x1f, 0x00
    .pushsection .smap, "a"; .quad 771b, 0; .popsection
.endm
.macro OPEN
772: .byte 0x0f, 0x1f, 0x00
    .pushsection .smap, "a"; .quad 772b, 1; .popsection
.endm
.section .mb2,"a"
.align 8
mb: .long 0xe85250d6, 0, mbe-mb, -(0xe85250d6 + (mbe-mb))
.align 8
    .short 5, 0; .long 20, 1280, 800, 32          /* a picture, please, any size will do */
.align 8
    .short 6, 0; .long 8                          /* modules on page borders */
.align 8
    .short 0, 0; .long 8
mbe:
.section .boot,"ax"
.code32
.globl start32
start32:
    cli
    cld
    movl %ebx, %ebp
    movl $stack0_end - KBASE, %esp
    /* tables: 512 GB of 1 GB or 2 MB steps is too much here, so 4 GB in 2 MB steps; C maps the rest */
    movl $pml4 - KBASE, %edi
    movl $pdpt - KBASE + 3, (%edi)
    movl $pdpt - KBASE + 3, 2048(%edi)
    movl $pdptk - KBASE + 3, 4088(%edi)
    movl $pdpt - KBASE, %edi
    movl $pd - KBASE + 3, %eax
    movl $4, %ecx
1:  movl %eax, (%edi)
    addl $4096, %eax
    addl $8, %edi
    loop 1b
    movl $pd - KBASE + 3, pdptk - KBASE + 4080
    movl $pd - KBASE + 4096 + 3, pdptk - KBASE + 4088
    movl $pd - KBASE, %edi
    movl $0x83, %eax
    movl $2048, %ecx
2:  movl %eax, (%edi)
    addl $0x200000, %eax
    addl $8, %edi
    loop 2b
    movl $pml4 - KBASE, %eax
    movl %eax, %cr3
    movl %cr4, %eax
    orl $0x6a0, %eax            /* PAE, PGE, FXSR, XMMEXCPT */
    movl %eax, %cr4
    movl $0xc0000080, %ecx
    rdmsr
    orl $0x901, %eax            /* long mode, NX, syscall */
    wrmsr
    movl %cr0, %eax
    andl $~0x0c, %eax
    orl $0x80010022, %eax       /* paging, write protect, FPU */
    movl %eax, %cr0
    lgdt gdtp32
    ljmp $8, $go64
.align 8
gdtp32: .short 31; .long gdt32
.align 8
gdt32: .quad 0, 0x00af9a000000ffff, 0x00cf92000000ffff, 0
.code64
go64:
    movw $16, %ax
    movw %ax, %ds
    movw %ax, %es
    movw %ax, %ss
    movabsq $hi, %rax
    jmp *%rax
.text
hi: movabsq $stack0_end, %rsp
    movl %ebp, %edi
    xorl %ebp, %ebp
    call kmain
    ud2

/* ---- interrupts ---- */
.macro PUSHR
    pushq %rdi; pushq %rsi; pushq %rdx; pushq %rcx; pushq %rax; pushq %r8; pushq %r9; pushq %r10; pushq %r11
    pushq %rbx; pushq %rbp; pushq %r12; pushq %r13; pushq %r14; pushq %r15
.endm
.macro POPR
    popq %r15; popq %r14; popq %r13; popq %r12; popq %rbp; popq %rbx; popq %r11; popq %r10; popq %r9; popq %r8
    popq %rax; popq %rcx; popq %rdx; popq %rsi; popq %rdi
.endm
.altmacro
.macro VEC n
v\n:
    .if (\n == 8) || (\n == 10) || (\n == 11) || (\n == 12) || (\n == 13) || (\n == 14) || (\n == 17)
    .else
    pushq $0
    .endif
    pushq $\n
    jmp trap
.endm
.set i, 0
.rept 256
    VEC %i
    .set i, i+1
.endr
.macro VREF n
    .quad v\n
.endm
.section .rodata
.globl vectors
vectors:
.set i, 0
.rept 256
    VREF %i
    .set i, i+1
.endr
.text
/* Another processor wants old translations dropped: no lock, nothing else. */
.globl flush_ipi
flush_ipi:
    pushq $0; pushq $0x42
    testb $3, 24(%rsp)
    jz 1f
    swapgs
1:  PUSHR
    SHUT
    cld
    call flush_c
    POPR
    testb $3, 24(%rsp)
    jz 1f
    swapgs
1:  addq $16, %rsp
    iretq
trap:
    testb $3, 24(%rsp)
    jz 1f
    swapgs
1:  PUSHR
    SHUT
    cld
    movq %rsp, %rdi
    call trap_c
.globl ret_user
ret_user:
    cli
    testb $3, 144(%rsp)
    jz 1f
    movq %rsp, %rdi
    call user_exit
    POPR
    addq $16, %rsp
    swapgs
    iretq
1:  POPR
    addq $16, %rsp
    iretq

/* ---- system calls ---- */
.globl sys_entry32
sys_entry32:                       /* syscall from 32-bit code (AMD): no such call; straight back, no stack touched */
    movl $-38, %eax
    sysretl
.globl sys_entry
sys_entry:
    swapgs
    movq %rsp, %gs:8
    movq %gs:0, %rsp
    pushq $0x2b; pushq %gs:8; pushq %r11; pushq $0x33; pushq %rcx; pushq $0; pushq $256
    PUSHR
    movq %rsp, %rdi
    call sys_c                  /* 0: the quick way back is safe */
    testl %eax, %eax
    jnz ret_user
    movq %rsp, %rdi
    call user_exit
    testl %eax, %eax
    jnz 2f
    POPR
    addq $16, %rsp
    movq (%rsp), %rcx
    movq 16(%rsp), %r11
    movq 24(%rsp), %rsp
    swapgs
    sysretq
2:  POPR
    addq $16, %rsp
    swapgs
    iretq

/* switch_to(&old->ksp, new->ksp) */
.globl switch_to
switch_to:
    pushq %rbx; pushq %rbp; pushq %r12; pushq %r13; pushq %r14; pushq %r15
    movq %rsp, (%rdi)
    movq %rsi, %rsp
    popq %r15; popq %r14; popq %r13; popq %r12; popq %rbp; popq %rbx
    ret
.globl new_thread
new_thread:
    jmp ret_user

/* ---- copies that may meet a bad address: 0, or -14 ---- */
.globl ucopy, ucopy_end, ucopy_bad, ustr, ustr_end
ucopy:
    OPEN
    cmpq $4, %rdx                /* a word is read and written in one go: another processor may be at it */
    je 4f
    movq %rdx, %rcx
    cmpq $64, %rdx
    jae 1f
    shrq $3, %rcx
    rep movsq
    movq %rdx, %rcx
    andq $7, %rcx
1:  rep movsb
    SHUT
    xorl %eax, %eax
    ret
4:  movl (%rsi), %ecx
    movl %ecx, (%rdi)
    SHUT
    xorl %eax, %eax
    ret
.globl ucas
ucas:                           /* (address, old, new) */
    OPEN
    movl %esi, %eax
    lock cmpxchgl %edx, (%rdi)
    SHUT
    sete %al
    movzbl %al, %eax
    ret
ucopy_end:
ustr:                           /* (k, u, max) -> length, or -36 */
    OPEN
    xorl %eax, %eax
1:  cmpq %rdx, %rax
    jae 2f
    movb (%rsi,%rax), %cl
    movb %cl, (%rdi,%rax)
    testb %cl, %cl
    jz 3f
    incq %rax
    jmp 1b
2:  movq $-36, %rax
3:  SHUT
    ret
ustr_end:
ucopy_bad:
    SHUT
    movq $-14, %rax
    ret
.globl load_segs
load_segs:                      /* after lgdt */
    movw $0x10, %ax
    movw %ax, %ds
    movw %ax, %es
    movw %ax, %ss
    popq %rax
    pushq $8
    pushq %rax
    lretq
/* Where the other processors begin: copied to 0x8000, in 16-bit mode. Everything is addressed from there. */
.section .rodata
.globl tramp, tramp_end, tr_cr3, tr_idx, tr_sp
tramp:
.code16
    cli
    cld
    xorw %ax, %ax
    movw %ax, %ds
    lgdtl (tr_gdt - tramp + 0x8000)
    movl %cr0, %eax
    orl $1, %eax
    movl %eax, %cr0
    ljmpl $0x18, $(tr32 - tramp + 0x8000)
.code32
tr32:
    movw $0x10, %ax
    movw %ax, %ds
    movw %ax, %es
    movw %ax, %ss
    movl (tr_cr3 - tramp + 0x8000), %eax
    movl %eax, %cr3
    movl %cr4, %eax
    orl $0x6a0, %eax
    movl %eax, %cr4
    movl $0xc0000080, %ecx
    rdmsr
    orl $0x901, %eax
    wrmsr
    movl %cr0, %eax
    andl $~0x6000000c, %eax     /* caches on, too */
    orl $0x80010022, %eax
    movl %eax, %cr0
    ljmp $8, $(tr64 - tramp + 0x8000)
.code64
tr64:
    movq (tr_sp - tramp + 0x8000), %rsp
    movl (tr_idx - tramp + 0x8000), %edi
    xorl %ebp, %ebp
    movabsq $ap_main, %rax
    call *%rax
    ud2
.align 8
tr_gdtd: .quad 0, 0x00af9a000000ffff, 0x00cf92000000ffff, 0x00cf9a000000ffff
tr_gdt: .short 31; .long tr_gdtd - tramp + 0x8000
.align 8
tr_sp: .quad 0
tr_cr3: .long 0
tr_idx: .long 0
tramp_end:
.section .bss
.align 4096
.globl pml4, pdpt, pdptk
pml4: .skip 4096
pdpt: .skip 4096
pdptk: .skip 4096
pd: .skip 16384
stack0: .skip 16384
stack0_end:
