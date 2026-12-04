# bKRNL

The original Xbox kernel's exports, for titles that [bJIT](https://github.com/raonygamer/bJIT) runs. Generic to Xbox titles; developed around BLACK (2006) and its host, Blackout.

> [!WARNING]
> bKRNL is in early development and experimental. It implements the exports one title needs so far, its API changes without notice, and it is not ready for use outside its own development. Builds are tested on Linux.

## Target

bJIT translates and runs a title's code; bKRNL is the kernel that code calls. `bkrnl::Kernel::attach` takes `KernelOptions`: the host folders for the disc and the hard disk partitions, a log sink for debug output, and console settings. It binds the exports bKRNL implements to the title's kernel imports in a `bjit::Recompiler`, and `start` runs the title's entry point on its first thread, with the processor control region, ETHREAD and TLS the Xbox kernel would give it. Exports that are not implemented stay unbound, so a title that calls one stops with its ordinal, which `bkrnl::exportName` turns into a name.

Implemented so far: `PsCreateSystemThreadEx`, `PsTerminateSystemThread` and `NtClose`.

The shared library is `libbkrnl.so` on Linux and `bKRNL.dll` on Windows. It links the shared bJIT, so that the kernel and its embedder share one recompiler.

## Layout

| Path | Contents |
| --- | --- |
| [bKRNL/](bKRNL/) | The library: static (`bKRNL::bKRNL`) and shared (`bKRNL::Shared`) |
| [tests/](tests/) | Unit tests, no game media needed |
| [cmake/](cmake/) | Dependency setup and toolchains |
| [vendor/](vendor/) | bJIT, used when bKRNL builds on its own |

## Building

```sh
git submodule update --init --recursive
git config core.hooksPath .githooks

cmake --preset linux-release
cmake --build --preset linux-release
ctest --preset linux-release
```

An embedder that already adds bJIT, before bKRNL, keeps its own: bKRNL links to the `bJIT::bJIT` target it finds.

## Licence

MIT. See [LICENSE](LICENSE). The export name table follows XboxXBE-Recomp's (MIT).
