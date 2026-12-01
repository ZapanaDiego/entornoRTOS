/*
 * switch.S — Cambio de contexto x86-64 System V (común S0–S3).
 *
 * Qué hace rtos_switch(old_sp, new_sp): guarda rbp/rbx/r12-r15 de la
 * tarea actual en su pila, guarda rsp en *old_sp, carga rsp=new_sp,
 * restaura registros de la destino y hace ret. Si es primera vez,
 * ret salta a task_trampoline; si no, vuelve donde se cedió.
 * S0–S3 usan el mismo switch; no distingue escenarios.
 */
    .text # Sección de código
    .globl rtos_switch # Hace visible el símbolo al linker/C
    .type rtos_switch, @function # Marca como función para objdump
rtos_switch: # Entrada: rdi=*old_sp, rsi=new_sp (ABI System V)
    pushq %rbp # Guarda rbp callee-saved en pila actual
    pushq %rbx # Guarda rbx
    pushq %r12 # Guarda r12
    pushq %r13 # Guarda r13
    pushq %r14 # Guarda r14
    pushq %r15 # Guarda r15 (6 pushes = 48 B, mantiene layout de task_stack_init)

    movq %rsp, (%rdi) # *old_sp = rsp actual (salva pila de la saliente)
    movq %rsi, %rsp # rsp = pila de la entrante (conmuta)

    popq %r15 # Restaura r15 de la entrante
    popq %r14 # Restaura r14
    popq %r13 # Restaura r13
    popq %r12 # Restaura r12
    popq %rbx # Restaura rbx
    # Restaura rbp y salta a task_trampoline (1ª vez) o al punto de cesión
    popq %rbp
    ret

    .size rtos_switch, .-rtos_switch # Tamaño para depurador/objdump

    .section .note.GNU-stack,"",@progbits # Marca pila no ejecutable (seguridad)
