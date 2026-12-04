.intel_syntax noprefix
.code32
.set DATA, 0x12000
.set RAISE, DATA+0
.set UNWIND, DATA+4
.set TERMINATE, DATA+8
.set MARK, DATA+0x100
.globl _start
_start:
  push offset outer
  push dword ptr fs:[0]
  mov dword ptr fs:[0], esp
  push offset inner
  push dword ptr fs:[0]
  mov dword ptr fs:[0], esp
  sub esp, 0x50
  mov dword ptr [esp], 0xE0001234
  mov dword ptr [esp+4], 1
  mov dword ptr [esp+8], 0
  mov dword ptr [esp+12], 0
  mov dword ptr [esp+16], 0
  push esp
  call dword ptr [RAISE]
  mov dword ptr [MARK+12], 0xBAD
  hlt
inner:
  mov ecx, [esp+4]
  test dword ptr [ecx+4], 6
  jz 1f
  mov dword ptr [MARK], 3
1:
  mov eax, 1
  ret
outer:
  mov ecx, [esp+4]
  test dword ptr [ecx+4], 6
  jnz 2f
  mov eax, [ecx]
  mov dword ptr [MARK+4], eax
  mov ebx, [esp+8]
  push 0
  push ecx
  push 0
  push ebx
  call dword ptr [UNWIND]
  mov esp, ebx
  pop dword ptr fs:[0]
  add esp, 4
  mov eax, fs:[0]
  mov dword ptr [MARK+8], eax
  push 0x1234
  call dword ptr [TERMINATE]
  hlt
2:
  mov eax, 1
  ret
