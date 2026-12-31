# bKRNL

The original Xbox kernel's exports, for titles that [bJIT](https://github.com/raonygamer/bJIT) runs. Generic to Xbox titles; developed around BLACK (2006) and its host, [bRunner](https://github.com/raonygamer/bRunner).

> [!NOTE]
> bKRNL is incomplete, and is not expected to become a complete Xbox kernel. It already does what it was built for: running BLACK under bRunner.
>
> It implements the exports that title needs, and further work is expected to focus mainly on performance rather than on coverage. Its API may change without notice.

## Platforms

| Platform | Status |
| --- | --- |
| Linux, x86-64 | Tested; runs BLACK in bRunner |
| Android, AArch64 | Tested; runs BLACK in bRunner's Android build |
| Windows, x86-64 | Cross-compiled with the `windows-cross` preset. Passes the same unit tests under Wine, which serves only as a test harness; the game itself has run on Windows, in bRunner's Windows build |

## Target

bJIT translates and runs a title's code; bKRNL is the kernel that code calls.

- `bkrnl::Kernel::attach` binds the exports bKRNL implements to the title's kernel imports in a `bjit::guest::Machine`.
- `start` runs the title's entry point on its first thread, with the processor control region, ETHREAD and TLS the Xbox kernel would give it.
- Exports that are not implemented stay unbound, so a title that calls one stops with its ordinal, which `bkrnl::exportName` turns into a name.

The kernel is written once, over a small host backend per platform; see [CONVENTIONS.md](CONVENTIONS.md).

### Options

`KernelOptions` gives the kernel its host side:

| Option | Meaning |
| --- | --- |
| `Disc` | The title's disc as a `DiscImage`, which it sees as `\Device\CdRom0` |
| `DiscRoot` | Without `Disc`, the folder the title sees as its disc |
| `DiscFiles` | Files served over the disc's, by path, which the embedder can add and take away while the title runs |
| `StorageRoot` | The folder for the hard disk: `Partition1` to `Partition7` as subfolders, or for a partition without its folder, the one named for its drive letter (`E`, `C`, `X`, `Y`, `Z`, `F`, `G`), and the disk's own sectors in `Partition0.bin` |
| `Log` | Receives the title's `DbgPrint` output and the kernel's diagnostics; standard error without one |
| `LogCategories` | What `Log` receives (below); `Kernel::SetLogCategories` changes them later |
| `Widescreen` | The console setting titles read to choose their aspect ratio |
| `Speakers` | The console's audio setting, stereo, mono or surround, which titles read to choose how they mix; `Kernel::SetSpeakers` changes it later |

By default, `Log` receives the title's debug output and the kernel's diagnostics. On request it also receives the threads the title starts and ends, the memory it allocates and frees, the files it opens and the sections it loads. Those need the `BKRNL_LOGGING` option, which only debug builds have by default.

### Disc images

`DiscImage` (`<bkrnl/DiscImage.hpp>`) reads a disc's file system, XDVDFS, from an image:

- of the game's volume alone, as extract-xiso makes them;
- or of the whole disc, as redump's are, with the video partition first.

It reads the directories once as it opens the image, in a few milliseconds. Each read of a file is then one read of the image where the file lies, so the title streams its films and sounds from it as from a folder.

An embedder reads files from it too, such as the title's `default.xbe`, and asks which it has with `contains`, which reads none.

### Provided files

`ProvidedFiles` (`<bkrnl/io/ProvidedFiles.hpp>`) holds files that exist only in the embedder's memory. The title opens, reads and queries one as if the disc held it, in place of the disc's own where both have the path. Several paths can share one file. Its bytes are composed once, by the first thread to need them, and an open handle keeps them after the path is removed. Directory listings show the disc alone.

## What it implements

Every kernel import of BLACK is bound. With them, BLACK runs through the XDK's startup, mounting its save and cache drives and reading the console settings.

The libraries that drive the console's hardware, such as Direct3D and DirectSound, are the embedder's to replace. With bRunner replacing them, BLACK plays its videos, its menus and its gameplay.

| Subsystem | Covers |
| --- | --- |
| Memory | A 4 GiB commit budget shared by virtual memory, kernel stacks, pool and contiguous allocations. The cached and write-combined views share a 64 MiB physical window |
| Dispatcher | Waits on events, semaphores, mutants, timers and threads; DPCs on a kernel DPC thread; alertable waits and user APCs |
| Objects | Handles, pointer references, named objects and the object types |
| Threads | Thread creation, suspension, priorities, IRQL, and the end of the title when its last thread ends; host threads that call title code through `bjit::guest::Machine::Call` become kernel threads of their own, with the image's TLS, until they exit |
| IO | The disc, from an image or a host folder, and the hard disk and its partitions over host folders, symbolic links, synchronous and asynchronous file IO, directory listing, volume queries, and formatting a partition |
| Runtime library | Critical sections, strings, time conversion, status codes, `DbgPrint`, and structured exception dispatch and unwinding |
| HAL and system | AV and interrupt setup, non-volatile settings, shutdown, timing, the console's data exports, SHA-1 and HMAC, and section loading |

Hardware that the XDK's own libraries drive, such as the GPU and the audio processor, is not emulated: interrupts can be connected but never fire.

The shared library is `libbKRNL.so` on Linux and `bKRNL.dll` on Windows. It links the shared bJIT, so that the kernel and its embedder share one recompiler.

## Layout

| Path | Contents |
| --- | --- |
| [bKRNL/](bKRNL/) | The library: static (`bKRNL::bKRNL`) and shared (`bKRNL::Shared`) |
| [tests/](tests/) | Unit tests and title code run on the kernel, from XBEs built in memory, no game media needed |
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

### Android

The `android-a64-debug` preset builds for Android on AArch64, with the NDK that `ANDROID_NDK_HOME` names. The tests run from the build's `bin` folder through `adb shell`, from `/data/local/tmp`, with the NDK's `libc++_shared.so` beside them and `LD_LIBRARY_PATH=.`.

### Embedding

An embedder that already adds bJIT, before bKRNL, keeps its own: bKRNL links to the `bJIT::bJIT` target it finds.

## Licence

MIT. See [LICENSE](LICENSE). The export name table follows XboxXBE-Recomp's (MIT).
