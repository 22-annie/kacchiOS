.section .text
.global ctxsw
.type ctxsw, @function
.equ PCB_ESP_OFFSET, 52
ctxsw:
    pushfl
    push %ebp
    push %edi
    push %esi
    push %ebx

    mov 24(%esp), %eax
    mov %esp, PCB_ESP_OFFSET(%eax)
    mov 28(%esp), %eax
    mov PCB_ESP_OFFSET(%eax), %esp

    pop %ebx
    pop %esi
    pop %edi
    pop %ebp
    popfl
    ret
.size ctxsw, .-ctxsw

.section .note.GNU-stack,"",@progbits
