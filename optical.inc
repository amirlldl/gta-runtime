; Read-only secondary DVD service. No access to hard disks or USB partitions.
; 609(buffer, count, byteOffset, expectedVolumeBytes). Up to 512 KiB per call.
optical_read:
 cmp byte [bare],0
 jne invalid
 test rsi,rsi
 jz zero
 cmp rsi,524288
 ja invalid
 rangecheck rdi,rsi
 test r10,2047
 jnz invalid
 mov rax,0x100000000
 cmp r10,rax
 ja invalid
 cmp rdx,r10
 jae invalid
 mov rax,r10
 sub rax,rdx
 cmp rsi,rax
 ja invalid
 mov [dvd_dst],rdi
 mov [dvd_count],rsi
 mov [dvd_offset],rdx
 shr r10,11
 dec r10
 mov [dvd_last],r10
 call leave_vm
 mov [vm_saved_sp],rsp
 lea rsp,[fwstack]
 call dvd_transfer
 mov rsp,[vm_saved_sp]
 push rax
 call enter_vm
 pop rax
 test rax,rax
 jnz .error
 mov rdi,[dvd_dst]
 mov rax,[dvd_offset]
 and eax,2047
 lea rsi,[sectorbuf]
 add rsi,rax
 mov rcx,[dvd_count]
 mov rax,rcx
 rep movsb
 ret
.error:
 mov rax,-5
 ret
dvd_transfer:
 cmp qword [dvd_io],0
 jne .read
 mov ecx,2
 lea rdx,[blockguid]
 xor r8d,r8d
 lea r9,[dvd_n]
 mov [savedsp],rsp
 and rsp,-16
 sub rsp,48
 lea rax,[dvd_handles]
 mov [rsp+32],rax
 mov rax,[boot]
 call [rax+312]
 mov rsp,[savedsp]
 test rax,rax
 jnz .ret
 xor ebp,ebp
.next:
 cmp rbp,[dvd_n]
 jae .release
 mov rax,[dvd_handles]
 mov rcx,[rax+rbp*8]
 inc rbp
 lea rdx,[blockguid]
 lea r8,[dvd_candidate]
 mov rax,[boot]
 fw [rax+152]
 test rax,rax
 jnz .next
 mov rcx,[dvd_candidate]
 mov rax,[rcx+8]
 cmp dword [rax+12],2048
 jne .next
 cmp byte [rax+5],1
 jne .next
 cmp byte [rax+6],0
 jne .next
 cmp byte [rax+7],1
 jne .next
 cmp dword [rax+16],4096
 ja .next
 mov rdx,[dvd_last]
 cmp [rax+24],rdx
 jne .next
 mov [dvd_io],rcx
 mov edx,[rax]
 mov [dvd_id],edx
.release:
 mov rcx,[dvd_handles]
 mov rax,[boot]
 fw [rax+72]
.read:
 mov rcx,[dvd_io]
 test rcx,rcx
 jz .fail
 mov rax,[rcx+8]
 mov rdx,[dvd_last]
 cmp [rax+24],rdx
 jne .fail
 mov edx,[dvd_id]
 mov r8,[dvd_offset]
 mov r9,r8
 shr r8,11
 and r9d,2047
 add r9,[dvd_count]
 add r9,2047
 and r9,-2048
 mov [savedsp],rsp
 and rsp,-16
 sub rsp,48
 lea rax,[sectorbuf]
 mov [rsp+32],rax
 call [rcx+24]
 mov rsp,[savedsp]
 test rax,rax
 jz .ret
.fail:
 mov qword [dvd_io],0
 mov eax,1
.ret:
 ret
%macro dvd_data 0
dvd_dst dq 0
dvd_count dq 0
dvd_offset dq 0
dvd_last dq 0
dvd_io dq 0
dvd_candidate dq 0
dvd_handles dq 0
dvd_n dq 0
dvd_id dd 0
%endmacro
