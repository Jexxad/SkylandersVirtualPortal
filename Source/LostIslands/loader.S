/* Small loader inside libLostIslands.so. Each patched function branches to its
 * trampoline (build.py puts those in the body of the replaced submitAchievement),
 * which sets ip to the call's number and jumps to start. start dlopens
 * libportalbridge.so once with the game's own dlopen/dlsym, keeps pb_dispatch in a
 * spare word after .bss (SLOT), and calls pb_dispatch(number, library base, &arguments).
 * No relocations: everything is relative to the library base. */
        .syntax unified
        .arm
        .text
start:
        push {r0, r1, r2, r3}
        push {r4, r5, r6, lr}
        mov r4, ip
        adr r5, start
        ldr r6, L_cave
        sub r5, r5, r6                  /* library base */
        ldr r6, L_slot
        ldr r0, [r5, r6]
        cmp r0, #0
        bne 3f
        adr r0, libname
        mov r1, #0
        ldr r6, L_dlopen
        ldr r6, [r5, r6]
        blx r6
        cmp r0, #0
        beq 8f
        adr r1, symname
        ldr r6, L_dlsym
        ldr r6, [r5, r6]
        blx r6
        cmp r0, #0
        beq 8f
        ldr r6, L_slot
        str r0, [r5, r6]
3:      mov ip, r0
        mov r0, r4
        mov r1, r5
        add r2, sp, #16                 /* the saved r0-r3, then the stack arguments */
        blx ip
8:      pop {r4, r5, r6, lr}
        add sp, sp, #16
        bx lr
L_cave:   .word CAVE
L_slot:   .word SLOT
L_dlopen: .word GOT_DLOPEN
L_dlsym:  .word GOT_DLSYM
libname: .asciz "libportalbridge.so"
symname: .asciz "pb_dispatch"
        .balign 4
