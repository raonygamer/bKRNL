#include "io/IOExports.hpp"

#include "Status.hpp"
#include "io/IOLayout.hpp"
#include "io/SymbolicLinkObject.hpp"
#include "objects/ObjectAttributes.hpp"

#include <algorithm>
#include <cstring>
#include <functional>

namespace bkrnl
{
    namespace
    {
        namespace ordinal
        {
            constexpr std::uint32_t IoCreateSymbolicLink = 67;
            constexpr std::uint32_t IoDeleteSymbolicLink = 69;
            constexpr std::uint32_t IofCompleteRequest = 87;
            constexpr std::uint32_t NtCreateFile = 190;
            constexpr std::uint32_t NtDeviceIoControlFile = 196;
            constexpr std::uint32_t NtFlushBuffersFile = 198;
            constexpr std::uint32_t NtFsControlFile = 200;
            constexpr std::uint32_t NtOpenFile = 202;
            constexpr std::uint32_t NtOpenSymbolicLinkObject = 203;
            constexpr std::uint32_t NtQueryDirectoryFile = 207;
            constexpr std::uint32_t NtQueryFullAttributesFile = 210;
            constexpr std::uint32_t NtQueryInformationFile = 211;
            constexpr std::uint32_t NtQuerySymbolicLinkObject = 215;
            constexpr std::uint32_t NtQueryVolumeInformationFile = 218;
            constexpr std::uint32_t NtReadFile = 219;
            constexpr std::uint32_t NtSetInformationFile = 226;
            constexpr std::uint32_t NtWriteFile = 236;
        }

        // Access rights that modify a file's data.
        constexpr std::uint32_t s_WriteAccess = 0x00000002 | 0x00000004 | 0x10000000 | 0x40000000;

        namespace disposition
        {
            constexpr std::uint32_t Supersede = 0;
            constexpr std::uint32_t Open = 1;
            constexpr std::uint32_t Create = 2;
            constexpr std::uint32_t OpenIf = 3;
            constexpr std::uint32_t Overwrite = 4;
            constexpr std::uint32_t OverwriteIf = 5;
        }

        namespace option
        {
            constexpr std::uint32_t DirectoryFile = 0x00000001;
            constexpr std::uint32_t SynchronousIO = 0x00000030;
            constexpr std::uint32_t NonDirectoryFile = 0x00000040;
            constexpr std::uint32_t DeleteOnClose = 0x00001000;
        }

        // IO_STATUS_BLOCK.Information after a create.
        namespace created
        {
            constexpr std::uint32_t Superseded = 0;
            constexpr std::uint32_t Opened = 1;
            constexpr std::uint32_t Created = 2;
            constexpr std::uint32_t Overwritten = 3;
        }

        namespace attribute
        {
            constexpr std::uint32_t ReadOnly = 0x01;
            constexpr std::uint32_t Directory = 0x10;
            constexpr std::uint32_t Normal = 0x80;
        }

        namespace information
        {
            constexpr std::uint32_t Directory = 1;
            constexpr std::uint32_t Basic = 4;
            constexpr std::uint32_t Standard = 5;
            constexpr std::uint32_t Internal = 6;
            constexpr std::uint32_t EA = 7;
            constexpr std::uint32_t Rename = 10;
            constexpr std::uint32_t Disposition = 13;
            constexpr std::uint32_t Position = 14;
            constexpr std::uint32_t Mode = 16;
            constexpr std::uint32_t Alignment = 17;
            constexpr std::uint32_t Allocation = 19;
            constexpr std::uint32_t EndOfFile = 20;
            constexpr std::uint32_t NetworkOpen = 34;
        }

        namespace volume
        {
            constexpr std::uint32_t Volume = 1;
            constexpr std::uint32_t Size = 3;
            constexpr std::uint32_t Device = 4;
            constexpr std::uint32_t Attribute = 5;
            constexpr std::uint32_t FullSize = 7;
        }

        namespace control
        {
            constexpr std::uint32_t DismountVolume = 0x00090020;
            constexpr std::uint32_t DiskGetDriveGeometry = 0x00070000;
            constexpr std::uint32_t DiskGetPartitionInfo = 0x00074004;
            constexpr std::uint32_t CDROMGetDriveGeometry = 0x0002404C;
        }

        // FILE_USE_FILE_POINTER_POSITION and FILE_WRITE_TO_END_OF_FILE, as byte offsets.
        constexpr std::int64_t s_UseFilePosition = -2;
        constexpr std::int64_t s_WriteToEnd = -1;

        // FATX clusters, and the partition size titles see at most.
        constexpr std::uint32_t s_ClusterSectors = 32;
        constexpr std::uint64_t s_MaximumPartitionSize = 8ull << 30;
        constexpr std::uint32_t s_MaximumNameLength = 42;
        // ObDosDevicesDirectory(): the pseudo handle XAPI gives as the root of drive letter
        // names, which are links in \??.
        constexpr std::uint32_t s_DosDevicesDirectory = 0xFFFFFFFD;
        // "FATX", the first bytes of a FATX volume's superblock.
        constexpr std::uint32_t s_FATXSignature = 0x58544146;

        std::uint32_t statusOf(host::FileError error)
        {
            switch (error)
            {
            case host::FileError::NotFound:
                return status::ObjectNameNotFound;
            case host::FileError::PathNotFound:
            case host::FileError::NotDirectory:
                return status::ObjectPathNotFound;
            case host::FileError::Exists:
                return status::ObjectNameCollision;
            case host::FileError::AccessDenied:
                return status::AccessDenied;
            case host::FileError::IsDirectory:
                return status::FileIsADirectory;
            case host::FileError::NotEmpty:
                return status::DirectoryNotEmpty;
            case host::FileError::DiskFull:
                return status::DiskFull;
            case host::FileError::NotImplemented:
                return status::NotImplemented;
            case host::FileError::Other:
                break;
            }
            return status::Unsuccessful;
        }

        std::uint32_t attributesOf(const host::FileStatus& file, const Device& device)
        {
            if (file.Directory)
            {
                return attribute::Directory | (device.readOnly() ? attribute::ReadOnly : 0);
            }
            return device.readOnly() || file.ReadOnly ? attribute::ReadOnly : attribute::Normal;
        }

        layout::FileNetworkOpenInformation networkOpenOf(const host::FileStatus& file, const Device& device)
        {
            return layout::FileNetworkOpenInformation{
                .CreationTime = file.LastWriteTime,
                .LastAccessTime = file.LastAccessTime,
                .LastWriteTime = file.LastWriteTime,
                .ChangeTime = file.ChangeTime,
                .AllocationSize = static_cast<std::int64_t>(file.AllocationSize),
                .EndOfFile = static_cast<std::int64_t>(file.Size),
                .FileAttributes = attributesOf(file, device),
                .Reserved = 0,
            };
        }

        void storeStatusBlock(bjit::guest::Address block, std::uint32_t status, std::uint32_t information)
        {
            if (block != 0)
            {
                bjit::guest::Store(block, layout::IO_STATUS_BLOCK{ status, information });
            }
        }

        template <typename T>
        std::uint32_t storeInformation(bjit::guest::Address out, std::uint32_t length, const T& value, std::uint32_t& written)
        {
            if (length < sizeof(T))
            {
                return status::InfoLengthMismatch;
            }
            bjit::guest::Store(out, value);
            written = sizeof(T);
            return status::Success;
        }

        // Matches a name against a mask with '*' and '?', ignoring case.
        bool matches(std::string_view name, std::string_view mask)
        {
            const auto lower = [](unsigned char c)
            {
                return c >= 'A' && c <= 'Z' ? c + 32 : c;
            };
            std::size_t n = 0, m = 0, star = std::string_view::npos, resume = 0;
            while (n < name.size())
            {
                if (m < mask.size() && (mask[m] == '?' || lower(mask[m]) == lower(name[n])))
                {
                    n++;
                    m++;
                }
                else if (m < mask.size() && mask[m] == '*')
                {
                    star = m++;
                    resume = n;
                }
                else if (star != std::string_view::npos)
                {
                    m = star + 1;
                    n = ++resume;
                }
                else
                {
                    return false;
                }
            }
            while (m < mask.size() && mask[m] == '*')
            {
                m++;
            }
            return m == mask.size();
        }

        std::int64_t loadInt64(bjit::guest::Address address)
        {
            return bjit::guest::Load<std::int64_t>(address);
        }

        bool isTrue(std::uint32_t boolean) noexcept
        {
            return (boolean & 0xFF) != 0;
        }
    }

    std::shared_ptr<FileObject> IOExports::referenceFile(std::uint32_t handle) const
    {
        auto object = m_Objects.reference(handle);
        if (!object || object->type() != ObjectType::File)
        {
            return nullptr;
        }
        return std::static_pointer_cast<FileObject>(std::move(object));
    }

    std::variant<ObjectNamespace::DevicePath, std::uint32_t> IOExports::resolveName(std::string_view name, std::uint32_t rootHandle) const
    {
        if (rootHandle == 0)
        {
            return m_Names.resolve(name, nullptr);
        }
        if (rootHandle == s_DosDevicesDirectory)
        {
            return m_Names.resolve(std::string("\\??\\").append(name), nullptr);
        }
        const auto root = referenceFile(rootHandle);
        if (!root)
        {
            return status::InvalidHandle;
        }
        return m_Names.resolve(name, root.get());
    }

    std::optional<IOExports::Completion> IOExports::completionFor(bjit::guest::CallFrame& frame, std::uint32_t eventIndex, std::uint32_t statusBlockIndex) const
    {
        Completion completion{ frame.GetArgument(statusBlockIndex), nullptr, frame.GetArgument(eventIndex + 1), frame.GetArgument(eventIndex + 2) };
        if (const std::uint32_t event = frame.GetArgument(eventIndex))
        {
            completion.Event = m_Objects.reference(event);
            if (!completion.Event || completion.Event->type() != ObjectType::Event)
            {
                return std::nullopt;
            }
        }
        return completion;
    }

    void IOExports::complete(const Completion& completion, FileObject& file, KernelThread* thread, TransferResult result)
    {
        storeStatusBlock(completion.StatusBlock, result.Status, result.Information);
        if (completion.Event)
        {
            m_Dispatcher.setEvent(completion.Event->body());
        }
        m_Dispatcher.setEvent(file.waitObject());
        if (completion.APCRoutine != 0 && thread)
        {
            m_Dispatcher.queueUserAPC(thread->Wait, UserAPC{ completion.APCRoutine, { completion.APCContext, completion.StatusBlock, 0 } });
        }
    }

    // NTSTATUS NtCreateFile(PHANDLE FileHandle, ACCESS_MASK DesiredAccess, POBJECT_ATTRIBUTES
    //     ObjectAttributes, PIO_STATUS_BLOCK IoStatusBlock, PLARGE_INTEGER AllocationSize,
    //     ULONG FileAttributes, ULONG ShareAccess, ULONG CreateDisposition, ULONG CreateOptions)
    void IOExports::createFile(bjit::guest::CallFrame& frame, std::uint32_t createDisposition, std::uint32_t options)
    {
        const bjit::guest::Address handleOut = frame.GetArgument(0);
        const std::uint32_t access = frame.GetArgument(1);
        const bjit::guest::Address attributes = frame.GetArgument(2);
        const bjit::guest::Address statusBlock = frame.GetArgument(3);
        const auto name = objectName(attributes);
        const auto fail = [&](std::uint32_t result)
        {
            m_Log.print(LogCategory::Files, "open failed: {}, status 0x{:08X}", name ? std::string_view(*name) : std::string_view("(unnamed)"), result);
            storeStatusBlock(statusBlock, result, 0);
            frame.SetResult(result);
        };

        if (!name)
        {
            fail(status::ObjectNameInvalid);
            return;
        }
        const auto resolved = resolveName(*name, bjit::guest::Load<layout::OBJECT_ATTRIBUTES>(attributes).RootDirectory);
        if (const auto* error = std::get_if<std::uint32_t>(&resolved))
        {
            fail(*error);
            return;
        }
        const auto& path = std::get<ObjectNamespace::DevicePath>(resolved);
        const Device& device = *path.Drive;
        const Volume& files = *device.Files;
        const bool write = (access & s_WriteAccess) != 0;
        const bool wantsDirectory = (options & option::DirectoryFile) != 0;
        std::unique_ptr<VolumeFile> file;
        std::uint32_t information = created::Opened;
        const bool volume = path.Volume && device.Kind == DeviceKind::Partition;
        if (volume)
        {
            // The partition's folder stands for its file system, made as it is written; its
            // sectors are not kept.
            if (write)
            {
                static_cast<void>(files.status({}));
            }
        }
        else if (device.isRaw())
        {
            // The disk's sectors: a host file that starts empty, so unwritten sectors read
            // as zeros.
            if (!path.Relative.empty())
            {
                fail(status::ObjectPathNotFound);
                return;
            }
            auto opened = files.open({}, host::OpenMode::Always, true, false);
            if (!opened)
            {
                fail(statusOf(opened.error()));
                return;
            }
            file = std::move(*opened);
        }
        else
        {

            const auto existing = files.status(path.Relative);
            if (!existing && existing.error() != host::FileError::NotFound)
            {
                fail(statusOf(existing.error()));
                return;
            }
            if (existing)
            {
                if (createDisposition == disposition::Create)
                {
                    fail(status::ObjectNameCollision);
                    return;
                }
                if (existing->Directory && (options & option::NonDirectoryFile))
                {
                    fail(status::FileIsADirectory);
                    return;
                }
                if (!existing->Directory && wantsDirectory)
                {
                    fail(status::NotADirectory);
                    return;
                }
                const bool truncate = createDisposition == disposition::Supersede || createDisposition == disposition::Overwrite || createDisposition == disposition::OverwriteIf;
                if (device.readOnly() && (write || truncate))
                {
                    fail(device.readOnly() && truncate ? status::MediaWriteProtected : status::AccessDenied);
                    return;
                }
                if (!existing->Directory)
                {
                    auto opened = files.open(path.Relative, host::OpenMode::Existing, write || truncate, truncate);
                    if (!opened)
                    {
                        fail(statusOf(opened.error()));
                        return;
                    }
                    file = std::move(*opened);
                    information = createDisposition == disposition::Supersede ? created::Superseded : truncate ? created::Overwritten
                                                                                                               : created::Opened;
                }
                else if (truncate)
                {
                    fail(status::FileIsADirectory);
                    return;
                }
            }
            else
            {
                if (createDisposition == disposition::Open || createDisposition == disposition::Overwrite)
                {
                    fail(files.status(parentOf(path.Relative)) ? status::ObjectNameNotFound : status::ObjectPathNotFound);
                    return;
                }
                if (device.readOnly())
                {
                    fail(status::MediaWriteProtected);
                    return;
                }
                if (!files.status(parentOf(path.Relative)))
                {
                    fail(status::ObjectPathNotFound);
                    return;
                }
                if (wantsDirectory)
                {
                    if (auto made = files.createDirectory(path.Relative); !made)
                    {
                        fail(statusOf(made.error()));
                        return;
                    }
                }
                else
                {
                    auto opened = files.open(path.Relative, host::OpenMode::New, true, false);
                    if (!opened)
                    {
                        fail(statusOf(opened.error()));
                        return;
                    }
                    file = std::move(*opened);
                }
                information = created::Created;
            }
        }

        const bjit::guest::Address body = m_Pool.allocate(sizeof(layout::FILE_OBJECT));
        if (body == 0)
        {
            fail(status::InsufficientResources);
            return;
        }
        auto object = std::make_shared<FileObject>(m_Pool, body, device, path.Relative, std::move(file), volume, (write || device.isRaw()) && !device.readOnly(), (options & option::SynchronousIO) != 0);
        object->DeletePending = (options & option::DeleteOnClose) != 0;
        bjit::guest::Store(handleOut, m_Objects.insert(std::move(object)));
        m_Log.print(LogCategory::Files, "{} {}{} → {}", information == created::Created ? "created" : "opened", *name, write ? " (write)" : "", files.describe(path.Relative));
        storeStatusBlock(statusBlock, status::Success, information);
        frame.SetResult(status::Success);
    }

    // A partition's sectors. Its file system is its volume's, so sectors read as zeros
    // and writes are dropped, except that writing a new FATX superblock formats it: the
    // partition starts over empty, as the cache partitions do when a title claims one.
    IOExports::TransferResult IOExports::transferVolume(FileObject& file, bool write, std::uint64_t offset, bjit::guest::Address buffer, std::uint32_t length)
    {
        if (!write)
        {
            std::memset(bjit::guest::ToPointer<void>(buffer), 0, length);
            bjit::guest::WriteMarks::Note(buffer, length);
            return { status::Success, length, offset + length };
        }
        if (offset == 0 && length >= 4 && bjit::guest::Load<std::uint32_t>(buffer) == s_FATXSignature)
        {
            if (!file.device().Files->format())
            {
                return { status::Unsuccessful, 0 };
            }
        }
        return { status::Success, length, offset + length };
    }

    IOExports::TransferResult IOExports::transferNow(FileObject& file, bool write, std::uint64_t offset, bjit::guest::Address buffer, std::uint32_t length, bool appendToEnd)
    {
        if (file.isVolume())
        {
            return transferVolume(file, write, offset, buffer, length);
        }
        const VolumeFile& host = *file.file();
        if (appendToEnd)
        {
            const auto current = host.status();
            if (!current)
            {
                return { statusOf(current.error()), 0 };
            }
            offset = current->Size;
        }
        if (write)
        {
            const auto written = host.write(offset, { bjit::guest::ToPointer<const std::byte>(buffer), length });
            if (!written)
            {
                return { statusOf(written.error()), 0 };
            }
            return { status::Success, static_cast<std::uint32_t>(*written), offset + *written };
        }
        // The host's kernel writes title memory here, which only this reports.
        const auto read = host.read(offset, { bjit::guest::ToPointer<std::byte>(buffer), length });
        if (!read)
        {
            return { statusOf(read.error()), 0 };
        }
        bjit::guest::WriteMarks::Note(buffer, static_cast<std::uint32_t>(*read));
        if (file.device().isRaw() && *read < length)
        {
            std::memset(bjit::guest::ToPointer<std::byte>(buffer) + *read, 0, length - *read);
            bjit::guest::WriteMarks::Note(buffer + static_cast<bjit::guest::Address>(*read), length - static_cast<std::uint32_t>(*read));
            return { status::Success, length, offset + length };
        }
        if (*read == 0 && length != 0)
        {
            return { status::EndOfFile, 0 };
        }
        return { status::Success, static_cast<std::uint32_t>(*read), offset + *read };
    }

    // NTSTATUS NtReadFile(HANDLE FileHandle, HANDLE Event, PIO_APC_ROUTINE ApcRoutine, PVOID
    //     ApcContext, PIO_STATUS_BLOCK IoStatusBlock, PVOID Buffer, ULONG Length,
    //     PLARGE_INTEGER ByteOffset), and NtWriteFile with the same parameters.
    void IOExports::transfer(bjit::guest::CallFrame& frame, bool write)
    {
        const auto file = referenceFile(frame.GetArgument(0));
        if (!file)
        {
            frame.SetResult(status::InvalidHandle);
            return;
        }
        if (file->isDirectory() || (file->isVolume() && !file->isSynchronous()))
        {
            frame.SetResult(status::InvalidDeviceRequest);
            return;
        }
        if (write && !file->canWrite())
        {
            frame.SetResult(file->device().readOnly() ? status::MediaWriteProtected : status::AccessDenied);
            return;
        }
        const auto completion = completionFor(frame, 1, 4);
        if (!completion)
        {
            frame.SetResult(status::InvalidHandle);
            return;
        }
        const bjit::guest::Address buffer = frame.GetArgument(5);
        const std::uint32_t length = frame.GetArgument(6);
        const bjit::guest::Address offsetIn = frame.GetArgument(7);
        const std::int64_t offset = offsetIn != 0 ? loadInt64(offsetIn) : s_UseFilePosition;
        const bool appendToEnd = write && offset == s_WriteToEnd;
        const bool usePosition = offset == s_UseFilePosition;

        if (file->isSynchronous())
        {
            TransferResult result;
            {
                std::scoped_lock lock(file->Mutex);
                std::int64_t start = offset;
                if (appendToEnd)
                {
                    start = 0;
                }
                else if (usePosition)
                {
                    start = file->position();
                }
                result = transferNow(*file, write, static_cast<std::uint64_t>(start), buffer, length, appendToEnd);
                if (result.Status == status::Success)
                {
                    file->setPosition(static_cast<std::int64_t>(result.End));
                }
            }
            complete(*completion, *file, m_Threads.current(), result);
            frame.SetResult(result.Status);
            return;
        }
        if (usePosition || offset < s_WriteToEnd)
        {
            frame.SetResult(status::InvalidParameter);
            return;
        }

        storeStatusBlock(completion->StatusBlock, status::Pending, 0);
        if (completion->Event)
        {
            m_Dispatcher.resetEvent(completion->Event->body());
        }
        m_Dispatcher.resetEvent(file->waitObject());
        KernelThread* const thread = m_Threads.current();
        std::shared_ptr<KernelThread> issuer = thread ? thread->shared_from_this() : nullptr;
        m_Queue.submit([this, file, issuer = std::move(issuer), completion = *completion, write, start = appendToEnd ? 0 : offset, buffer, length, appendToEnd]
        {
            const TransferResult result = transferNow(*file, write, static_cast<std::uint64_t>(start), buffer, length, appendToEnd);
            complete(completion, *file, issuer.get(), result);
        });
        frame.SetResult(status::Pending);
    }

    std::uint32_t IOExports::queryInformation(FileObject& file, bjit::guest::Address out, std::uint32_t length, std::uint32_t informationClass, std::uint32_t& written)
    {
        if (informationClass == information::Position)
        {
            std::scoped_lock lock(file.Mutex);
            return storeInformation(out, length, file.position(), written);
        }
        if (informationClass == information::Mode)
        {
            return storeInformation(out, length, file.isSynchronous() ? 0x20u : 0u, written);
        }
        if (informationClass == information::Alignment || informationClass == information::EA)
        {
            return storeInformation(out, length, 0u, written);
        }
        if (informationClass == information::Internal)
        {
            // The same for each name of the file, as its case does not matter.
            std::string key = file.device().Name + '\\' + file.relativePath();
            std::ranges::transform(key, key.begin(), [](unsigned char c)
            {
                return static_cast<char>(c >= 'A' && c <= 'Z' ? c + 32 : c);
            });
            return storeInformation(out, length, static_cast<std::uint64_t>(std::hash<std::string>{}(key)), written);
        }
        if (file.isVolume())
        {
            return status::InvalidParameter;
        }
        const auto current = file.file() ? file.file()->status() : file.device().Files->status(file.relativePath());
        if (!current)
        {
            return statusOf(current.error());
        }
        const auto open = networkOpenOf(*current, file.device());
        switch (informationClass)
        {
        case information::Basic:
            return storeInformation(out, length, layout::FileBasicInformation{ open.CreationTime, open.LastAccessTime, open.LastWriteTime, open.ChangeTime, open.FileAttributes, 0 }, written);
        case information::Standard:
            return storeInformation(out, length, layout::FileStandardInformation{ open.AllocationSize, open.EndOfFile, 1, static_cast<std::uint8_t>(file.DeletePending), static_cast<std::uint8_t>(current->Directory), {} }, written);
        case information::NetworkOpen:
            return storeInformation(out, length, open, written);
        default:
            return status::InvalidInfoClass;
        }
    }

    std::uint32_t IOExports::setInformation(FileObject& file, bjit::guest::Address in, std::uint32_t length, std::uint32_t informationClass)
    {
        const auto need = [&](std::uint32_t size)
        {
            return length >= size;
        };
        if (informationClass == information::Position)
        {
            if (!need(8))
            {
                return status::InfoLengthMismatch;
            }
            const std::int64_t position = loadInt64(in);
            if (position < 0)
            {
                return status::InvalidParameter;
            }
            std::scoped_lock lock(file.Mutex);
            file.setPosition(position);
            return status::Success;
        }
        if (informationClass == information::Basic)
        {
            // Times and attributes are the host's.
            return need(sizeof(layout::FileBasicInformation)) ? status::Success : status::InfoLengthMismatch;
        }
        if (file.device().readOnly())
        {
            return status::MediaWriteProtected;
        }
        switch (informationClass)
        {
        case information::Disposition:
            if (!need(1))
            {
                return status::InfoLengthMismatch;
            }
            if (file.isDirectory() && file.device().Files->list(file.relativePath()).value_or(std::vector<host::DirectoryEntry>{}).size() != 0)
            {
                return status::DirectoryNotEmpty;
            }
            file.DeletePending = bjit::guest::Load<std::uint8_t>(in) != 0;
            return status::Success;
        case information::EndOfFile:
        case information::Allocation: {
            if (!need(8))
            {
                return status::InfoLengthMismatch;
            }
            if (!file.file())
            {
                return status::InvalidParameter;
            }
            if (informationClass == information::Allocation)
            {
                // Allocation is the host's; only shrinking below the end changes the file.
                const auto current = file.file()->status();
                if (!current || std::uint64_t(loadInt64(in)) >= current->Size)
                {
                    return status::Success;
                }
            }
            const auto resized = file.file()->resize(static_cast<std::uint64_t>(loadInt64(in)));
            return resized ? status::Success : statusOf(resized.error());
        }
        case information::Rename: {
            // FILE_RENAME_INFORMATION: ReplaceIfExists, RootDirectory, then the new name.
            if (!need(0x10))
            {
                return status::InfoLengthMismatch;
            }
            const bool replace = bjit::guest::Load<std::uint8_t>(in) != 0;
            const auto resolved = resolveName(readANSIString(in + 8), bjit::guest::Load<std::uint32_t>(in + 4));
            if (const auto* error = std::get_if<std::uint32_t>(&resolved))
            {
                return *error;
            }
            const auto& target = std::get<ObjectNamespace::DevicePath>(resolved);
            if (target.Drive != &file.device())
            {
                return status::NotSupported;
            }
            std::scoped_lock lock(file.Mutex);
            if (const auto renamed = file.device().Files->rename(file.relativePath(), target.Relative, replace); !renamed)
            {
                return statusOf(renamed.error());
            }
            file.moved(target.Relative);
            return status::Success;
        }
        default:
            return status::InvalidInfoClass;
        }
    }

    std::uint32_t IOExports::queryVolume(FileObject& file, bjit::guest::Address out, std::uint32_t length, std::uint32_t informationClass, std::uint32_t& written)
    {
        const Device& device = file.device();
        const std::uint32_t sector = device.sectorSize();
        const std::uint32_t clusterSectors = device.readOnly() ? 1 : s_ClusterSectors;
        const std::uint64_t cluster = std::uint64_t(sector) * clusterSectors;
        std::uint64_t capacity = 0;
        std::uint64_t available = 0;
        if (informationClass == volume::Size || informationClass == volume::FullSize)
        {
            const auto space = device.Files->space();
            if (!space)
            {
                return statusOf(space.error());
            }
            capacity = std::min(space->Capacity, s_MaximumPartitionSize);
            available = device.readOnly() ? 0 : std::min(space->Available, capacity);
        }
        switch (informationClass)
        {
        case volume::Size:
            return storeInformation(out, length, layout::FileFsSizeInformation{ std::int64_t(capacity / cluster), std::int64_t(available / cluster), clusterSectors, sector }, written);
        case volume::FullSize:
            return storeInformation(out, length, layout::FileFsFullSizeInformation{ std::int64_t(capacity / cluster), std::int64_t(available / cluster), std::int64_t(available / cluster), clusterSectors, sector }, written);
        case volume::Device: {
            const std::uint32_t values[2] = { bjit::guest::Load<std::uint8_t>(device.Object + static_cast<bjit::guest::Address>(offsetof(layout::DEVICE_OBJECT, DeviceType))), device.readOnly() ? 0x3u : 0u };
            return storeInformation(out, length, values, written);
        }
        case volume::Volume: {
            // FILE_FS_VOLUME_INFORMATION, without a label.
            struct VolumeInformation
            {
                std::int64_t VolumeCreationTime;
                std::uint32_t VolumeSerialNumber;
                std::uint32_t VolumeLabelLength;
                std::uint8_t SupportsObjects;
                std::uint8_t Padding[7];
            };

            return storeInformation(out, length, VolumeInformation{ 0, 0x12345678 + device.Partition, 0, 0, {} }, written);
        }
        case volume::Attribute: {
            // FILE_FS_ATTRIBUTE_INFORMATION, with an 8-bit file system name.
            const std::string_view name = device.readOnly() ? "UDF" : "FATX";
            if (length < 12 + name.size())
            {
                return status::BufferOverflow;
            }
            bjit::guest::Store<std::uint32_t>(out, 0);
            bjit::guest::Store<std::uint32_t>(out + 4, s_MaximumNameLength);
            bjit::guest::Store<std::uint32_t>(out + 8, static_cast<std::uint32_t>(name.size()));
            std::memcpy(bjit::guest::ToPointer<char>(out + 12), name.data(), name.size());
            bjit::guest::WriteMarks::Note(out + 12, static_cast<std::uint32_t>(name.size()));
            written = static_cast<std::uint32_t>(12 + name.size());
            return status::Success;
        }
        default:
            return status::InvalidInfoClass;
        }
    }

    std::uint32_t IOExports::queryDirectory(FileObject& file, bjit::guest::Address out, std::uint32_t length, std::uint32_t informationClass, bjit::guest::Address mask, bool restart, std::uint32_t& written)
    {
        if (!file.isDirectory())
        {
            return status::InvalidParameter;
        }
        if (informationClass != information::Directory)
        {
            return status::InvalidInfoClass;
        }
        std::scoped_lock lock(file.Mutex);
        const bool first = !file.Listing || restart;
        if (first)
        {
            auto listing = file.device().Files->list(file.relativePath());
            if (!listing)
            {
                return statusOf(listing.error());
            }
            file.Listing = std::move(*listing);
            file.NextEntry = 0;
            // A restart without a mask keeps the first one.
            if (mask != 0)
            {
                file.Mask = readANSIString(mask);
            }
            if (file.Mask.empty())
            {
                file.Mask = "*";
            }
        }
        const std::vector<host::DirectoryEntry>& entries = *file.Listing;
        while (file.NextEntry < entries.size() && !matches(entries[file.NextEntry].Name, file.Mask))
        {
            file.NextEntry++;
        }
        if (file.NextEntry == entries.size())
        {
            return first ? status::NoSuchFile : status::NoMoreFiles;
        }
        const host::DirectoryEntry& entry = entries[file.NextEntry];
        const auto open = networkOpenOf(entry.Status, file.device());
        const layout::FileDirectoryInformation header{
            .NextEntryOffset = 0,
            .FileIndex = static_cast<std::uint32_t>(file.NextEntry),
            .CreationTime = open.CreationTime,
            .LastAccessTime = open.LastAccessTime,
            .LastWriteTime = open.LastWriteTime,
            .ChangeTime = open.ChangeTime,
            .EndOfFile = open.EndOfFile,
            .AllocationSize = open.AllocationSize,
            .FileAttributes = open.FileAttributes,
            .FileNameLength = static_cast<std::uint32_t>(entry.Name.size()),
        };
        if (length < sizeof(header))
        {
            return status::InfoLengthMismatch;
        }
        bjit::guest::Store(out, header);
        const std::size_t room = length - sizeof(header);
        const std::size_t copied = std::min(room, entry.Name.size());
        std::memcpy(bjit::guest::ToPointer<char>(out + sizeof(header)), entry.Name.data(), copied);
        bjit::guest::WriteMarks::Note(out + static_cast<bjit::guest::Address>(sizeof(header)), static_cast<std::uint32_t>(copied));
        written = static_cast<std::uint32_t>(sizeof(header) + copied);
        if (copied < entry.Name.size())
        {
            return status::BufferOverflow;
        }
        file.NextEntry++;
        return status::Success;
    }

    std::uint32_t IOExports::deviceControl(FileObject& file, std::uint32_t code, bjit::guest::Address out, std::uint32_t length, std::uint32_t& written)
    {
        const Device& device = file.device();
        std::uint64_t capacity = s_MaximumPartitionSize;
        if (const auto space = device.Files->space())
        {
            capacity = std::min(space->Capacity, s_MaximumPartitionSize);
        }
        switch (code)
        {
        case control::DiskGetDriveGeometry:
        case control::CDROMGetDriveGeometry: {
            // Fixed media, with the capacity as one track per cylinder.
            const std::uint32_t sectorsPerTrack = 1;
            return storeInformation(out, length, layout::DiskGeometry{ std::int64_t(capacity / device.sectorSize()), device.readOnly() ? 11u : 12u, 1, sectorsPerTrack, device.sectorSize() }, written);
        }
        case control::DiskGetPartitionInfo:
            if (device.Kind != DeviceKind::Partition)
            {
                return status::InvalidDeviceRequest;
            }
            return storeInformation(out, length, layout::PartitionInformation{ 0, std::int64_t(capacity), 0, device.Partition, 0x0E, 0, 1, 0 }, written);
        default:
            return status::InvalidDeviceRequest;
        }
    }

    void IOExports::bind(ExportTable& exports)
    {
        using bjit::guest::CallFrame;
        using bjit::guest::CallingConvention;

        exports.bind(ordinal::NtCreateFile, CallingConvention::Stdcall, 9, [this](CallFrame& frame)
        {
            createFile(frame, frame.GetArgument(7), frame.GetArgument(8));
        });
        // NTSTATUS NtOpenFile(PHANDLE FileHandle, ACCESS_MASK DesiredAccess, POBJECT_ATTRIBUTES
        //     ObjectAttributes, PIO_STATUS_BLOCK IoStatusBlock, ULONG ShareAccess, ULONG OpenOptions)
        exports.bind(ordinal::NtOpenFile, CallingConvention::Stdcall, 6, [this](CallFrame& frame)
        {
            createFile(frame, disposition::Open, frame.GetArgument(5));
        });
        exports.bind(ordinal::NtReadFile, CallingConvention::Stdcall, 8, [this](CallFrame& frame)
        {
            transfer(frame, false);
        });
        exports.bind(ordinal::NtWriteFile, CallingConvention::Stdcall, 8, [this](CallFrame& frame)
        {
            transfer(frame, true);
        });

        // NTSTATUS NtQueryInformationFile(HANDLE FileHandle, PIO_STATUS_BLOCK IoStatusBlock,
        //     PVOID FileInformation, ULONG Length, FILE_INFORMATION_CLASS FileInformationClass)
        exports.bind(ordinal::NtQueryInformationFile, CallingConvention::Stdcall, 5, [this](CallFrame& frame)
        {
            const auto file = referenceFile(frame.GetArgument(0));
            if (!file)
            {
                frame.SetResult(status::InvalidHandle);
                return;
            }
            std::uint32_t written = 0;
            const std::uint32_t result = queryInformation(*file, frame.GetArgument(2), frame.GetArgument(3), frame.GetArgument(4), written);
            storeStatusBlock(frame.GetArgument(1), result, written);
            frame.SetResult(result);
        });
        // NTSTATUS NtSetInformationFile(HANDLE FileHandle, PIO_STATUS_BLOCK IoStatusBlock,
        //     PVOID FileInformation, ULONG Length, FILE_INFORMATION_CLASS FileInformationClass)
        exports.bind(ordinal::NtSetInformationFile, CallingConvention::Stdcall, 5, [this](CallFrame& frame)
        {
            const auto file = referenceFile(frame.GetArgument(0));
            if (!file)
            {
                frame.SetResult(status::InvalidHandle);
                return;
            }
            const std::uint32_t result = setInformation(*file, frame.GetArgument(2), frame.GetArgument(3), frame.GetArgument(4));
            storeStatusBlock(frame.GetArgument(1), result, 0);
            frame.SetResult(result);
        });
        // NTSTATUS NtQueryVolumeInformationFile(HANDLE FileHandle, PIO_STATUS_BLOCK
        //     IoStatusBlock, PVOID FsInformation, ULONG Length, FS_INFORMATION_CLASS FsInformationClass)
        exports.bind(ordinal::NtQueryVolumeInformationFile, CallingConvention::Stdcall, 5, [this](CallFrame& frame)
        {
            const auto file = referenceFile(frame.GetArgument(0));
            if (!file)
            {
                frame.SetResult(status::InvalidHandle);
                return;
            }
            std::uint32_t written = 0;
            const std::uint32_t result = queryVolume(*file, frame.GetArgument(2), frame.GetArgument(3), frame.GetArgument(4), written);
            storeStatusBlock(frame.GetArgument(1), result, written);
            frame.SetResult(result);
        });
        // NTSTATUS NtQueryFullAttributesFile(POBJECT_ATTRIBUTES ObjectAttributes,
        //     PFILE_NETWORK_OPEN_INFORMATION FileInformation)
        exports.bind(ordinal::NtQueryFullAttributesFile, CallingConvention::Stdcall, 2, [this](CallFrame& frame)
        {
            const bjit::guest::Address attributes = frame.GetArgument(0);
            const auto name = objectName(attributes);
            if (!name)
            {
                frame.SetResult(status::ObjectNameInvalid);
                return;
            }
            const auto resolved = resolveName(*name, bjit::guest::Load<layout::OBJECT_ATTRIBUTES>(attributes).RootDirectory);
            if (const auto* error = std::get_if<std::uint32_t>(&resolved))
            {
                frame.SetResult(*error);
                return;
            }
            const auto& path = std::get<ObjectNamespace::DevicePath>(resolved);
            const auto current = path.Drive->Files->status(path.Relative);
            if (!current)
            {
                frame.SetResult(statusOf(current.error()));
                return;
            }
            bjit::guest::Store(frame.GetArgument(1), networkOpenOf(*current, *path.Drive));
            frame.SetResult(status::Success);
        });
        // NTSTATUS NtQueryDirectoryFile(HANDLE FileHandle, HANDLE Event, PIO_APC_ROUTINE
        //     ApcRoutine, PVOID ApcContext, PIO_STATUS_BLOCK IoStatusBlock, PVOID FileInformation,
        //     ULONG Length, FILE_INFORMATION_CLASS FileInformationClass, POBJECT_STRING
        //     FileName, BOOLEAN RestartScan)
        exports.bind(ordinal::NtQueryDirectoryFile, CallingConvention::Stdcall, 10, [this](CallFrame& frame)
        {
            const auto file = referenceFile(frame.GetArgument(0));
            const auto completion = completionFor(frame, 1, 4);
            if (!file || !completion)
            {
                frame.SetResult(status::InvalidHandle);
                return;
            }
            std::uint32_t written = 0;
            const std::uint32_t result = queryDirectory(*file, frame.GetArgument(5), frame.GetArgument(6), frame.GetArgument(7), frame.GetArgument(8), isTrue(frame.GetArgument(9)), written);
            complete(*completion, *file, m_Threads.current(), { result, written });
            frame.SetResult(result);
        });
        // NTSTATUS NtFlushBuffersFile(HANDLE FileHandle, PIO_STATUS_BLOCK IoStatusBlock)
        exports.bind(ordinal::NtFlushBuffersFile, CallingConvention::Stdcall, 2, [this](CallFrame& frame)
        {
            const auto file = referenceFile(frame.GetArgument(0));
            if (!file)
            {
                frame.SetResult(status::InvalidHandle);
                return;
            }
            std::uint32_t result = status::Success;
            if (file->file() && file->canWrite())
            {
                const auto flushed = file->file()->flush();
                result = flushed ? status::Success : statusOf(flushed.error());
            }
            storeStatusBlock(frame.GetArgument(1), result, 0);
            frame.SetResult(result);
        });
        // NTSTATUS NtFsControlFile(HANDLE FileHandle, HANDLE Event, PIO_APC_ROUTINE ApcRoutine,
        //     PVOID ApcContext, PIO_STATUS_BLOCK IoStatusBlock, ULONG FsControlCode, PVOID
        //     InputBuffer, ULONG InputBufferLength, PVOID OutputBuffer, ULONG OutputBufferLength),
        //     and NtDeviceIoControlFile with the same parameters.
        exports.bind(ordinal::NtFsControlFile, CallingConvention::Stdcall, 10, [this](CallFrame& frame)
        {
            const auto file = referenceFile(frame.GetArgument(0));
            const auto completion = completionFor(frame, 1, 4);
            if (!file || !completion)
            {
                frame.SetResult(status::InvalidHandle);
                return;
            }
            // Volumes stay mounted: the host owns them.
            const std::uint32_t result = frame.GetArgument(5) == control::DismountVolume ? status::Success : status::InvalidDeviceRequest;
            complete(*completion, *file, m_Threads.current(), { result, 0 });
            frame.SetResult(result);
        });
        exports.bind(ordinal::NtDeviceIoControlFile, CallingConvention::Stdcall, 10, [this](CallFrame& frame)
        {
            const auto file = referenceFile(frame.GetArgument(0));
            const auto completion = completionFor(frame, 1, 4);
            if (!file || !completion)
            {
                frame.SetResult(status::InvalidHandle);
                return;
            }
            std::uint32_t written = 0;
            const std::uint32_t result = deviceControl(*file, frame.GetArgument(5), frame.GetArgument(8), frame.GetArgument(9), written);
            complete(*completion, *file, m_Threads.current(), { result, written });
            frame.SetResult(result);
        });

        // NTSTATUS IoCreateSymbolicLink(POBJECT_STRING SymbolicLinkName, POBJECT_STRING DeviceName)
        exports.bind(ordinal::IoCreateSymbolicLink, CallingConvention::Stdcall, 2, [this](CallFrame& frame)
        {
            frame.SetResult(m_Names.createLink(readANSIString(frame.GetArgument(0)), readANSIString(frame.GetArgument(1))));
        });
        // NTSTATUS IoDeleteSymbolicLink(POBJECT_STRING SymbolicLinkName)
        exports.bind(ordinal::IoDeleteSymbolicLink, CallingConvention::Stdcall, 1, [this](CallFrame& frame)
        {
            frame.SetResult(m_Names.deleteLink(readANSIString(frame.GetArgument(0))));
        });
        // NTSTATUS NtOpenSymbolicLinkObject(PHANDLE LinkHandle, POBJECT_ATTRIBUTES ObjectAttributes)
        exports.bind(ordinal::NtOpenSymbolicLinkObject, CallingConvention::Stdcall, 2, [this](CallFrame& frame)
        {
            const auto name = objectName(frame.GetArgument(1));
            if (!name)
            {
                frame.SetResult(status::ObjectNameInvalid);
                return;
            }
            const bjit::guest::Address attributes = frame.GetArgument(1);
            const bool dosDevices = bjit::guest::Load<layout::OBJECT_ATTRIBUTES>(attributes).RootDirectory == s_DosDevicesDirectory;
            auto target = m_Names.linkTarget(dosDevices ? std::string("\\??\\").append(*name) : *name);
            if (!target)
            {
                frame.SetResult(status::ObjectNameNotFound);
                return;
            }
            const bjit::guest::Address body = m_Pool.allocate(SymbolicLinkObject::BodySize);
            if (body == 0)
            {
                frame.SetResult(status::InsufficientResources);
                return;
            }
            bjit::guest::Store(frame.GetArgument(0), m_Objects.insert(std::make_shared<SymbolicLinkObject>(m_Pool, body, std::move(*target))));
            frame.SetResult(status::Success);
        });
        // NTSTATUS NtQuerySymbolicLinkObject(HANDLE LinkHandle, POBJECT_STRING LinkTarget,
        //     PULONG ReturnedLength)
        exports.bind(ordinal::NtQuerySymbolicLinkObject, CallingConvention::Stdcall, 3, [this](CallFrame& frame)
        {
            const auto object = m_Objects.reference(frame.GetArgument(0));
            if (!object || object->type() != ObjectType::SymbolicLink)
            {
                frame.SetResult(object ? status::ObjectTypeMismatch : status::InvalidHandle);
                return;
            }
            const std::string& target = static_cast<const SymbolicLinkObject&>(*object).target();
            const bjit::guest::Address out = frame.GetArgument(1);
            auto string = bjit::guest::Load<layout::ANSI_STRING>(out);
            if (const bjit::guest::Address returned = frame.GetArgument(2))
            {
                bjit::guest::Store(returned, static_cast<std::uint32_t>(target.size()));
            }
            if (string.MaximumLength < target.size())
            {
                frame.SetResult(status::BufferTooSmall);
                return;
            }
            std::memcpy(bjit::guest::ToPointer<char>(string.Buffer), target.data(), target.size());
            bjit::guest::WriteMarks::Note(string.Buffer, static_cast<std::uint32_t>(target.size()));
            string.Length = static_cast<std::uint16_t>(target.size());
            bjit::guest::Store(out, string);
            frame.SetResult(status::Success);
        });
        // VOID FASTCALL IofCompleteRequest(PIRP Irp, CCHAR PriorityBoost): the kernel sends
        // no IRPs to the title, so there are none of its own to complete.
        exports.bind(ordinal::IofCompleteRequest, CallingConvention::Fastcall, 2, [](CallFrame&)
        {
        });
    }
}
