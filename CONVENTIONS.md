# C++ conventions

Use C++23 for bKRNL.

| Construct | Convention | Example |
| --- | --- | --- |
| Namespace | Lowercase letters, no separators within a name | `bkrnl` |
| Class, struct, enum | PascalCase | `Kernel`, `HandleTable` |
| Freestanding function with a plain, unqualified name declared directly in the global namespace | PascalCase | `::CreateKernel` |
| Free function in a named or anonymous namespace, including helpers with internal linkage | camelCase | `bkrnl::exportName`, `roundUp` |
| Member function, including static member functions | camelCase | `bindExports`, `uniqueID` |
| Public data member, including static members and function-pointer fields | PascalCase | `StackSize`, `Handles` |
| Non-public instance data | `m_` followed by PascalCase | `m_State` |
| Non-public static members and internal variables with static storage | `s_` followed by PascalCase | `s_ExportNames` |
| `constexpr` variable, at any scope: namespace, class, function or template | PascalCase, without `s_` | `PageSize`, `MaxHandles` |

A `constexpr` variable is named in PascalCase wherever it is declared, as a value fixed at compile time, rather than by the rules for its scope.

Reserve PascalCase function names for plain freestanding functions in the global namespace. Determine scope at the declaration, even when a call site uses an unqualified name. Constructors, destructors, operators and externally mandated entry point spellings such as `main` retain their language or ABI names.

Keep acronyms fully uppercase wherever they appear in identifiers and filenames. Examples include API, ABI, TLS, KPCR, ETHREAD, XBE and ID. The project is spelled bKRNL. Namespace names and the `<bkrnl/...>` include directory stay lowercase, and macros use the `BKRNL_` prefix. Xbox kernel structures keep their published names, such as `KTHREAD` and `NtTib`. Preserve externally specified spellings in third-party interfaces, serialized keys and generated code.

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

## Platforms

bKRNL is one kernel. Exports, objects and their semantics are written once, in platform-independent code, on a small host backend underneath: the primitives the kernel needs from the operating system, such as waiting and signalling, clocks and files. Only the backend is per platform, and it implements each primitive natively: Linux in `libbKRNL.so`, Win32 in `bKRNL.dll`.

Keep the backend in `bKRNL/src/host/`. Declare each primitive in a platform-independent header and implement it in files with a `POSIX` or `Windows` suffix, selected in CMake, as bJIT does. Keep backend interfaces at the level of primitives, not kernel exports, so that kernel logic never forks by platform. Keep `#ifdef` to small spots inside the backend. Do not emulate one platform's API on the other.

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

Format project C and C++ sources with clang-format 23.1.5 and the repository's [.clang-format](.clang-format). Formatting is enforced:

- `bash tools/format.sh --write` formats the working tree, `--check` verifies it.
- The [pre-commit hook](.githooks/pre-commit) rejects unformatted staged files. Enable it once per clone with `git config core.hooksPath .githooks`.
- `ctest` runs the check as the `format` test, and CI runs it on every push and pull request.

Separate adjacent definition blocks, including struct and class definitions, with one blank line.

A braced list sits on one line, or is a full block: the opening brace ends the line, the elements follow indented one level, and the closing brace starts its own line. It never begins on one line and goes on aligned under it. With `ColumnLimit: 0` clang-format keeps the breaks it is given, so this is kept by hand. A trailing comma after the last element makes clang-format put each element on its own line; leave it out where the elements are rows, as in a lookup table.

Do not chain the conditional operator (`a ? x : b ? y : z`): clang-format always breaks such a chain across aligned lines. Choose among more than two with an `if`/`else if` chain, a `switch` or a function of its own; a single `? :` is fine. Nor make one operand of `? :` a lambda or anything else that spans lines: name it first.

## Logs

Logs are for someone reading a terminal or a log file to find what happened, not prose addressed to a reader. The documentation style of comments does not apply to them.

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
