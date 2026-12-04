.intel_syntax noprefix
.code32
.set DATA, 0x12000
.set CREATE, DATA+0
.set WRITE, DATA+4
.set READ, DATA+8
.set CLOSE, DATA+12
.set TERMINATE, DATA+16
.set WRITENAME_ATTR, DATA+0x40
.set READNAME_ATTR, DATA+0x50
.set HANDLE, DATA+0x60
.set IOSB, DATA+0x68
.set PAYLOAD, DATA+0x70
.set MARK, DATA+0x100
.globl _start
_start:
  push 0x60
  push 5
  push 0
  push 0x80
  push 0
  push offset IOSB
  push offset WRITENAME_ATTR
  push 0xC0100000
  push offset HANDLE
  call dword ptr [CREATE]
  mov dword ptr [MARK], eax
  push 0
  push 4
  push offset PAYLOAD
  push offset IOSB
  push 0
  push 0
  push 0
  push dword ptr [HANDLE]
  call dword ptr [WRITE]
  mov dword ptr [MARK+4], eax
  push dword ptr [HANDLE]
  call dword ptr [CLOSE]
  push 0x60
  push 1
  push 0
  push 0x80
  push 0
  push offset IOSB
  push offset READNAME_ATTR
  push 0x80100000
  push offset HANDLE
  call dword ptr [CREATE]
  mov dword ptr [MARK+8], eax
  push 0
  push 8
  push offset MARK+0x10
  push offset IOSB
  push 0
  push 0
  push 0
  push dword ptr [HANDLE]
  call dword ptr [READ]
  mov dword ptr [MARK+12], eax
  mov eax, dword ptr [IOSB+4]
  mov dword ptr [MARK+0x18], eax
  push 0
  call dword ptr [TERMINATE]
  hlt
