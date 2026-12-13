# C++ conventions

Use C++23 for bKRNL.

| Construct | Convention | Example |
| --- | --- | --- |
| Namespace | Lowercase letters, no separators within a name | `bkrnl`, `bkrnl::xdvdfs` |
| Class, struct, enum, type alias | PascalCase | `Kernel`, `HandleTable` |
| Function of any kind: free, member or static | PascalCase | `ExportTable::Bind`, `Kernel::Attach` |
| Public data member, including function-pointer fields | PascalCase | `StackSize`, `Handles` |
| Private or protected data member | camelCase, without a prefix | `kernelData` |
| Static member, constant or variable with static storage, public or not | PascalCase, without a prefix | `ExportNames` |
| `constexpr` variable, at any scope: namespace, class, function or template | PascalCase | `PageSize`, `Dispatcher::MaximumWaitObjects` |
| Enumerator | PascalCase | `LogCategory::Threads` |
| Local variable and parameter | camelCase | `entryPoint` |
| Macro | `BKRNL_` followed by uppercase words joined by underscores | `BKRNL_API` |

A `constexpr` variable is named in PascalCase wherever it is declared, as a value fixed at compile time, rather than by the rules for its scope.

Name an accessor for what it does: `Get` followed by what it returns, `Set` followed by what it changes, and `Is`, `Has` or `Can` for a question whose answer is true or false, as `GetPool`, `SetSpeakers`, `IsMirrored` and `IsWriteCombinedMapped`. Constructors, destructors, operators and externally mandated spellings such as `main` keep their language or ABI names.

Private members and locals share camelCase, so a local or parameter must never take the name of a member it would hide. bKRNL builds with `-Werror=shadow`, which refuses such code: name the parameter for its role instead, as `machine` for the `bjit::guest::Machine` a class keeps as `recompiler`.

Keep acronyms fully uppercase wherever they appear in identifiers and filenames. Examples include API, ABI, TLS, KPCR, ETHREAD, XBE and ID. A camelCase name that starts with one writes it all lowercase, as `dpcQueue`. The project is spelled bKRNL. Namespace names and the `<bkrnl/...>` include directory stay lowercase, and macros use the `BKRNL_` prefix. Xbox kernel structures keep their published names, such as `KTHREAD` and `NtTib`. Preserve externally specified spellings in third-party interfaces, serialized keys and generated code.

## JSON

Use lowercase `snake_case` for project-defined JSON property names, including acronyms. For example, use `entry_point` and `image_sha1`. Preserve published field names when reading existing schemas and follow the required spelling in third-party schemas.

## Organization

The root `CMakeLists.txt` is the solution. `bKRNL/` is the library and `tests/` its tests. Shared CMake modules and toolchains live in `cmake/`, third-party submodules in `vendor/`, scripts in `tools/`.

Executables follow the platform: lowercase words joined by hyphens on Linux, as `bkrnl-tests`, and the project's casing on Windows, as `bKRNLTests.exe`. Libraries keep the project's casing on every platform: `libbKRNL.so`, `bKRNL.dll`.

Design around objects with clear responsibilities and ownership. Keep invariants, resource lifetimes and cleanup with the class that owns the state. Group related types in feature subfolders. Split independently changing responsibilities, such as objects, threads, memory, files and each group of exports, into separate files and feature subfolders.

Name a class for its role. A class that owns or manages things of a kind is named for what it does with them, as `HookManager` or `BindingTable`, not as their plural (`Hooks`, `Bindings`). Plural names suit a bundle of values that together describe one thing, as `Settings`, `Statistics` or `TranslationOptions`.

Name C++ files after the principal type or responsibility using PascalCase and the extensions `.hpp` and `.cpp`. For example, the handle table belongs in `bKRNL/src/objects/HandleTable.hpp` and `HandleTable.cpp`. Put declarations in the header and implementation in the source.

Code written once for each architecture or platform goes in a subfolder named for it, under the feature's folder, with the same file names in each, never in a suffix: `bKRNL/src/host/posix/HostFile.cpp`, not `HostFilePOSIX.cpp`. Architectures are named `i386` (the title's), `amd64`, `aarch64` and `aarch32`; platforms `posix` and `windows`.

Publish library headers under `<bkrnl/*.hpp>`, for example `<bkrnl/Kernel.hpp>`. Decorate exported symbols with `BKRNL_API`.

## Documentation comments

Document code with Doxygen comments. Every namespace, class, struct, enum and its values, function, type alias, constant and data member declared in a header has one, public or internal; so do declarations in a source file that other code in it relies on, such as an anonymous namespace's helpers. Plain `//` comments are for implementation notes inside function bodies, and for nothing that documents a declaration.

- Write them as `///` line comments directly above the declaration. A data member or enum value may take a trailing `///<` on its own line instead, where the comment is short.
- The first sentence is the summary: what the thing is or does, ending with a period. It is used as the brief description, so do not write `@brief`. Further paragraphs follow after a `///` line of their own.
- Name every parameter with `@param name` and what it is, every template parameter with `@tparam`, and the result with `@return`, unless the function returns nothing. Say which values make it fail and how, with `@return` or a paragraph of its own.
- Use `@note` for what a caller must not miss, such as threading or lifetime requirements, `@see` to point at related declarations, and `@p name` to refer to a parameter in running text.
- Record each assumption about BLACK the code relies on, with its evidence, in the comment of the declaration that relies on it, under `@note`.
- Describe behaviour and contracts: what it does, what it needs, what it guarantees and why. Do not restate the declaration's name or type, and do not narrate the code line by line.

```cpp
/// Allocates pool memory for the title, as ExAllocatePoolWithTag does.
///
/// @param size The bytes wanted; rounded up to the pool's granularity.
/// @param tag The four characters the title tags the block with.
/// @return The block's guest address, or 0 where the pool is exhausted.
/// @note Thread-safe: guest threads call it at once.
bjit::guest::Address Allocate(std::uint32_t size, std::uint32_t tag);
```

## Platforms

bKRNL is one kernel. Exports, objects and their semantics are written once, in platform-independent code, on a small host backend underneath: the primitives the kernel needs from the operating system, such as waiting and signalling, clocks and files. Only the backend is per platform, and it implements each primitive natively: Linux in `libbKRNL.so`, Win32 in `bKRNL.dll`.

Keep the backend in `bKRNL/src/host/`. Declare each primitive in a platform-independent header and implement it in files under `posix/` and `windows/` with the same filename. CMake selects the implementation for the host. Keep backend interfaces at the level of primitives, not kernel exports, so that kernel logic never forks by platform. Keep `#ifdef` to small spots inside the backend. Do not emulate one platform's API on the other.

## Kernel exports

Bind each export in the subsystem that owns its objects. Name its ordinal once, as a constant with the export's public name, and document its signature above the implementation. Leave exports that are not implemented unbound, so that a title calling one stops with the ordinal instead of running on a guess.

## Memory layouts and addresses

The title shares the process's address space through bJIT: a title address converts to a process pointer unchanged. Pointer fields in title layouts are 32 bits wide (`bjit::Address`), because native pointers are 64 bits wide.

Model kernel structures the title reads with named types under `bkrnl::layout`, using fixed-width members and explicit padding. Give every title function, global or fixed address that code refers to a descriptive name, define it once on its owning type with the evidence for it, and use the name instead of a raw address. Record the executable revision or evidence for inferred layouts, and check field offsets and structure sizes at compile time where known.

## Dependencies

bJIT is the only dependency, a git submodule under `vendor/` used when bKRNL builds on its own; an embedder that already has bJIT provides it instead. Do not edit it from this repository. Adding a dependency is an architectural decision that needs approval.

## Building

Compile with 80% of the machine's processor cores, rounded down and at least one, so that the rest of the machine stays responsive: for example `cmake --build <build directory> -j $(( $(nproc) * 4 / 5 ))`.

## Formatting

Format project C and C++ sources with clang-format 23.1.5 and the repository's [.clang-format](./.clang-format). Formatting is enforced:

- `bash tools/format.sh --write` formats the working tree, `--check` verifies it.
- The [pre-commit hook](.githooks/pre-commit) rejects unformatted staged files. Enable it once per clone with `git config core.hooksPath .githooks`.
- `ctest` runs the check as the `format` test, and CI runs it on every push and pull request.

Separate adjacent definition blocks, including struct and class definitions, with one blank line.

A braced list sits on one line, or is a full block: the opening brace ends the line, the elements follow indented one level, and the closing brace starts its own line. It never begins on one line and goes on aligned under it. With `ColumnLimit: 0` clang-format keeps the breaks it is given, so this is kept by hand. A trailing comma after the last element makes clang-format put each element on its own line; leave it out where the elements are rows, as in a lookup table.

Do not chain the conditional operator (`a ? x : b ? y : z`): clang-format always breaks such a chain across aligned lines. Choose among more than two with an `if`/`else if` chain, a `switch` or a function of its own; a single `? :` is fine. Nor make one operand of `? :` a lambda or anything else that spans lines: name it first.

## Logs

Logs are for someone reading a terminal or a log file to find what happened, not prose addressed to a reader. The rules for Doxygen comments apply to declarations only.

- Start with the subsystem as a lowercase tag, `vulkan:` or `[bKRNL file]`, then the event or state in as few words as carry it: `vulkan: HDR10 available`, not `vulkan: the window can show HDR10`.
- Name things by their technical names, not by descriptions of them: `title mapped at native addresses`, not `title memory: at its own addresses`.
- Put values as `name value` or `name=value` pairs, units included, after the event: `thread 24 started at 0x000259CB, stack 64 KB`.
- No full sentences, no articles or possessives that carry nothing, no explanations of why the event matters, no addressing the user.
- A warning or error says what failed and on what, then the cause where it is known: `mods: my-mod: load failed: missing symbol Foo`.
- Keep one event per line, and wording stable, so that lines can be searched and compared between runs.

## File references in agent sessions

When an agent or session message refers to a file, folder or line, write it as a Markdown link with a path relative to the repository root, so it opens from the editor:

| Reference | Form |
| --- | --- |
| File | `[Kernel.hpp](bKRNL/include/bkrnl/Kernel.hpp)` |
| Line | `[Kernel.cpp:20](bKRNL/src/Kernel.cpp#L20)` |
| Line range | `[Kernel.cpp:20-27](bKRNL/src/Kernel.cpp#L20-L27)` |
| Folder | `[tests/](tests/)` |

Do not use backticks or HTML tags in place of a link. Link documents in the repository to each other the same way, relative to the document. Name a file outside the repository by its complete absolute path.

## Commits

Author commits as `contact@raony.dev`.
