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
        /// The export ordinals of the IO manager's functions.
        namespace ordinal
        {
            constexpr std::uint32_t IoCreateSymbolicLink = 67;          ///< IoCreateSymbolicLink.
            constexpr std::uint32_t IoDeleteSymbolicLink = 69;          ///< IoDeleteSymbolicLink.
            constexpr std::uint32_t IofCompleteRequest = 87;            ///< IofCompleteRequest.
            constexpr std::uint32_t NtCreateFile = 190;                 ///< NtCreateFile.
            constexpr std::uint32_t NtDeviceIoControlFile = 196;        ///< NtDeviceIoControlFile.
            constexpr std::uint32_t NtFlushBuffersFile = 198;           ///< NtFlushBuffersFile.
            constexpr std::uint32_t NtFsControlFile = 200;              ///< NtFsControlFile.
            constexpr std::uint32_t NtOpenFile = 202;                   ///< NtOpenFile.
            constexpr std::uint32_t NtOpenSymbolicLinkObject = 203;     ///< NtOpenSymbolicLinkObject.
            constexpr std::uint32_t NtQueryDirectoryFile = 207;         ///< NtQueryDirectoryFile.
            constexpr std::uint32_t NtQueryFullAttributesFile = 210;    ///< NtQueryFullAttributesFile.
            constexpr std::uint32_t NtQueryInformationFile = 211;       ///< NtQueryInformationFile.
            constexpr std::uint32_t NtQuerySymbolicLinkObject = 215;    ///< NtQuerySymbolicLinkObject.
            constexpr std::uint32_t NtQueryVolumeInformationFile = 218; ///< NtQueryVolumeInformationFile.
            constexpr std::uint32_t NtReadFile = 219;                   ///< NtReadFile.
            constexpr std::uint32_t NtSetInformationFile = 226;         ///< NtSetInformationFile.
            constexpr std::uint32_t NtWriteFile = 236;                  ///< NtWriteFile.
        }

        /// Access rights that modify a file's data: FILE_WRITE_DATA, FILE_APPEND_DATA,
        /// GENERIC_ALL and GENERIC_WRITE.
        constexpr std::uint32_t WriteAccess = 0x00000002 | 0x00000004 | 0x10000000 | 0x40000000;

        /// NtCreateFile's CreateDisposition values.
        namespace disposition
        {
            constexpr std::uint32_t Supersede = 0;   ///< FILE_SUPERSEDE: replace or create.
            constexpr std::uint32_t Open = 1;        ///< FILE_OPEN: open, or fail.
            constexpr std::uint32_t Create = 2;      ///< FILE_CREATE: create, or fail.
            constexpr std::uint32_t OpenIf = 3;      ///< FILE_OPEN_IF: open or create.
            constexpr std::uint32_t Overwrite = 4;   ///< FILE_OVERWRITE: empty, or fail.
            constexpr std::uint32_t OverwriteIf = 5; ///< FILE_OVERWRITE_IF: empty or create.
        }

        /// NtCreateFile's CreateOptions flags.
        namespace option
        {
            constexpr std::uint32_t DirectoryFile = 0x00000001; ///< FILE_DIRECTORY_FILE.
            /// FILE_SYNCHRONOUS_IO_ALERT or FILE_SYNCHRONOUS_IO_NONALERT.
            constexpr std::uint32_t SynchronousIO = 0x00000030;
            constexpr std::uint32_t NonDirectoryFile = 0x00000040; ///< FILE_NON_DIRECTORY_FILE.
            constexpr std::uint32_t DeleteOnClose = 0x00001000;    ///< FILE_DELETE_ON_CLOSE.
        }

        /// IO_STATUS_BLOCK.Information after a create.
        namespace created
        {
            constexpr std::uint32_t Superseded = 0;  ///< FILE_SUPERSEDED.
            constexpr std::uint32_t Opened = 1;      ///< FILE_OPENED.
            constexpr std::uint32_t Created = 2;     ///< FILE_CREATED.
            constexpr std::uint32_t Overwritten = 3; ///< FILE_OVERWRITTEN.
        }

        /// FILE_ATTRIBUTE_ flags.
        namespace attribute
        {
            constexpr std::uint32_t ReadOnly = 0x01;  ///< FILE_ATTRIBUTE_READONLY.
            constexpr std::uint32_t Directory = 0x10; ///< FILE_ATTRIBUTE_DIRECTORY.
            constexpr std::uint32_t Normal = 0x80;    ///< FILE_ATTRIBUTE_NORMAL.
        }

        /// FILE_INFORMATION_CLASS values.
        namespace information
        {
            constexpr std::uint32_t Directory = 1;    ///< FileDirectoryInformation.
            constexpr std::uint32_t Basic = 4;        ///< FileBasicInformation.
            constexpr std::uint32_t Standard = 5;     ///< FileStandardInformation.
            constexpr std::uint32_t Internal = 6;     ///< FileInternalInformation.
            constexpr std::uint32_t EA = 7;           ///< FileEaInformation.
            constexpr std::uint32_t Rename = 10;      ///< FileRenameInformation.
            constexpr std::uint32_t Disposition = 13; ///< FileDispositionInformation.
            constexpr std::uint32_t Position = 14;    ///< FilePositionInformation.
            constexpr std::uint32_t Mode = 16;        ///< FileModeInformation.
            constexpr std::uint32_t Alignment = 17;   ///< FileAlignmentInformation.
            constexpr std::uint32_t Allocation = 19;  ///< FileAllocationInformation.
            constexpr std::uint32_t EndOfFile = 20;   ///< FileEndOfFileInformation.
            constexpr std::uint32_t NetworkOpen = 34; ///< FileNetworkOpenInformation.
        }

        /// FS_INFORMATION_CLASS values.
        namespace volume
        {
            constexpr std::uint32_t Volume = 1;    ///< FileFsVolumeInformation.
            constexpr std::uint32_t Size = 3;      ///< FileFsSizeInformation.
            constexpr std::uint32_t Device = 4;    ///< FileFsDeviceInformation.
            constexpr std::uint32_t Attribute = 5; ///< FileFsAttributeInformation.
            constexpr std::uint32_t FullSize = 7;  ///< FileFsFullSizeInformation.
        }

        /// IOCTL and FSCTL codes.
        namespace control
        {
            constexpr std::uint32_t DismountVolume = 0x00090020;        ///< FSCTL_DISMOUNT_VOLUME.
            constexpr std::uint32_t DiskGetDriveGeometry = 0x00070000;  ///< IOCTL_DISK_GET_DRIVE_GEOMETRY.
            constexpr std::uint32_t DiskGetPartitionInfo = 0x00074004;  ///< IOCTL_DISK_GET_PARTITION_INFO.
            constexpr std::uint32_t CDROMGetDriveGeometry = 0x0002404C; ///< IOCTL_CDROM_GET_DRIVE_GEOMETRY.
        }

        /// FILE_USE_FILE_POINTER_POSITION as a byte offset: the request starts at the file
        /// position.
        constexpr std::int64_t UseFilePosition = -2;
        /// FILE_WRITE_TO_END_OF_FILE as a byte offset: the write starts at the file's end.
        constexpr std::int64_t WriteToEnd = -1;

        /// The sectors of a FATX cluster.
        constexpr std::uint32_t ClusterSectors = 32;
        /// The partition size titles see at most.
        constexpr std::uint64_t MaximumPartitionSize = 8ull << 30;
        /// The longest file name FileFsAttributeInformation reports, as FATX allows.
        constexpr std::uint32_t MaximumNameLength = 42;
        /// ObDosDevicesDirectory(): the pseudo handle XAPI gives as the root of drive letter
        /// names, which are links in \\??.
        constexpr std::uint32_t DosDevicesDirectory = 0xFFFFFFFD;
        /// "FATX", the first bytes of a FATX volume's superblock.
        constexpr std::uint32_t FATXSignature = 0x58544146;

        /// Maps a host file error to the NTSTATUS a title expects.
        ///
        /// @param error The host's error.
        /// @return The NTSTATUS; Unsuccessful for Other.
        std::uint32_t StatusOf(host::FileError error)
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

        /// Gives a file's FILE_ATTRIBUTE_ flags.
        ///
        /// @param file What the volume holds about it.
        /// @param device The device it is on; everything on the disc is read-only.
        /// @return Its attributes.
        std::uint32_t AttributesOf(const host::FileStatus& file, const Device& device)
        {
            if (file.Directory)
            {
                return attribute::Directory | (device.IsReadOnly() ? attribute::ReadOnly : 0);
            }
            return device.IsReadOnly() || file.ReadOnly ? attribute::ReadOnly : attribute::Normal;
        }

        /// Gives a file's FILE_NETWORK_OPEN_INFORMATION, from which the other information
        /// classes are taken.
        ///
        /// @param file What the volume holds about it.
        /// @param device The device it is on.
        /// @return Its information; its creation time is its last write time, as the host
        ///         status keeps no creation time.
        layout::FileNetworkOpenInformation NetworkOpenOf(const host::FileStatus& file, const Device& device)
        {
            return layout::FileNetworkOpenInformation{
                .CreationTime = file.LastWriteTime,
                .LastAccessTime = file.LastAccessTime,
                .LastWriteTime = file.LastWriteTime,
                .ChangeTime = file.ChangeTime,
                .AllocationSize = static_cast<std::int64_t>(file.AllocationSize),
                .EndOfFile = static_cast<std::int64_t>(file.Size),
                .FileAttributes = AttributesOf(file, device),
                .Reserved = 0,
            };
        }

        /// Stores an IO_STATUS_BLOCK, where the title gave one.
        ///
        /// @param block Its guest address, or 0 for none.
        /// @param status The request's NTSTATUS.
        /// @param information What it reports besides.
        void StoreStatusBlock(bjit::guest::Address block, std::uint32_t status, std::uint32_t information)
        {
            if (block != 0)
            {
                bjit::guest::Store(block, layout::IO_STATUS_BLOCK{ status, information });
            }
        }

        /// Stores a query's answer in the title's buffer.
        ///
        /// @tparam T The answer's type, laid out as the title reads it.
        /// @param out The buffer.
        /// @param length Its bytes.
        /// @param value The answer.
        /// @param written Set to its size, where it fits.
        /// @return Success, or InfoLengthMismatch where it does not fit.
        template <typename T>
        std::uint32_t StoreInformation(bjit::guest::Address out, std::uint32_t length, const T& value, std::uint32_t& written)
        {
            if (length < sizeof(T))
            {
                return status::InfoLengthMismatch;
            }
            bjit::guest::Store(out, value);
            written = sizeof(T);
            return status::Success;
        }

        /// Matches a name against a mask with '*' and '?', ignoring case.
        ///
        /// @param name The name.
        /// @param mask The mask: '*' matches any characters, '?' any one.
        /// @return Whether it matches.
        bool Matches(std::string_view name, std::string_view mask)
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

        /// Loads a LARGE_INTEGER the title passes.
        ///
        /// @param address Its guest address.
        /// @return Its value.
        std::int64_t LoadInt64(bjit::guest::Address address)
        {
            return bjit::guest::Load<std::int64_t>(address);
        }

        /// Reads a BOOLEAN argument, of which only the low byte counts.
        ///
        /// @param boolean The argument.
        /// @return Whether its low byte is nonzero.
        bool IsTrue(std::uint32_t boolean) noexcept
        {
            return (boolean & 0xFF) != 0;
        }
    }

    std::shared_ptr<FileObject> IOExports::ReferenceFile(std::uint32_t handle) const
    {
        auto object = objects.Reference(handle);
        if (!object || object->GetType() != ObjectType::File)
        {
            return nullptr;
        }
        return std::static_pointer_cast<FileObject>(std::move(object));
    }

    std::variant<ObjectNamespace::DevicePath, std::uint32_t> IOExports::ResolveName(std::string_view name, std::uint32_t rootHandle) const
    {
        if (rootHandle == 0)
        {
            return names.Resolve(name, nullptr);
        }
        if (rootHandle == DosDevicesDirectory)
        {
            return names.Resolve(std::string("\\??\\").append(name), nullptr);
        }
        const auto root = ReferenceFile(rootHandle);
        if (!root)
        {
            return status::InvalidHandle;
        }
        return names.Resolve(name, root.get());
    }

    std::optional<IOExports::Completion> IOExports::CompletionFor(bjit::guest::CallFrame& frame, std::uint32_t eventIndex, std::uint32_t statusBlockIndex) const
    {
        Completion completion{ frame.GetArgument(statusBlockIndex), nullptr, frame.GetArgument(eventIndex + 1), frame.GetArgument(eventIndex + 2) };
        if (const std::uint32_t event = frame.GetArgument(eventIndex))
        {
            completion.Event = objects.Reference(event);
            if (!completion.Event || completion.Event->GetType() != ObjectType::Event)
            {
                return std::nullopt;
            }
        }
        return completion;
    }

    void IOExports::Complete(const Completion& completion, FileObject& file, KernelThread* thread, TransferResult result)
    {
        StoreStatusBlock(completion.StatusBlock, result.Status, result.Information);
        if (completion.Event)
        {
            dispatcher.SetEvent(completion.Event->GetBody());
        }
        dispatcher.SetEvent(file.GetWaitObject());
        if (completion.APCRoutine != 0 && thread)
        {
            dispatcher.QueueUserAPC(thread->Wait, UserAPC{ completion.APCRoutine, { completion.APCContext, completion.StatusBlock, 0 } });
        }
    }

    void IOExports::CreateFileObject(bjit::guest::CallFrame& frame, std::uint32_t createDisposition, std::uint32_t options)
    {
        const bjit::guest::Address handleOut = frame.GetArgument(0);
        const std::uint32_t access = frame.GetArgument(1);
        const bjit::guest::Address attributes = frame.GetArgument(2);
        const bjit::guest::Address statusBlock = frame.GetArgument(3);
        const auto name = ObjectName(attributes);
        const auto fail = [&](std::uint32_t result)
        {
            log.Print(LogCategory::Files, "open failed: {}, status 0x{:08X}", name ? std::string_view(*name) : std::string_view("(unnamed)"), result);
            StoreStatusBlock(statusBlock, result, 0);
            frame.SetResult(result);
        };

        if (!name)
        {
            fail(status::ObjectNameInvalid);
            return;
        }
        const auto resolved = ResolveName(*name, bjit::guest::Load<layout::OBJECT_ATTRIBUTES>(attributes).RootDirectory);
        if (const auto* error = std::get_if<std::uint32_t>(&resolved))
        {
            fail(*error);
            return;
        }
        const auto& path = std::get<ObjectNamespace::DevicePath>(resolved);
        const Device& device = *path.Drive;
        const Volume& files = *device.Files;
        const bool write = (access & WriteAccess) != 0;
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
                static_cast<void>(files.Status({}));
            }
        }
        else if (device.IsRaw())
        {
            // The disk's sectors: a host file that starts empty, so unwritten sectors read
            // as zeros.
            if (!path.Relative.empty())
            {
                fail(status::ObjectPathNotFound);
                return;
            }
            auto opened = files.Open({}, host::OpenMode::Always, true, false);
            if (!opened)
            {
                fail(StatusOf(opened.error()));
                return;
            }
            file = std::move(*opened);
        }
        else
        {

            const auto existing = files.Status(path.Relative);
            if (!existing && existing.error() != host::FileError::NotFound)
            {
                fail(StatusOf(existing.error()));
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
                if (device.IsReadOnly() && (write || truncate))
                {
                    fail(device.IsReadOnly() && truncate ? status::MediaWriteProtected : status::AccessDenied);
                    return;
                }
                if (!existing->Directory)
                {
                    auto opened = files.Open(path.Relative, host::OpenMode::Existing, write || truncate, truncate);
                    if (!opened)
                    {
                        fail(StatusOf(opened.error()));
                        return;
                    }
                    file = std::move(*opened);
                    if (truncate)
                    {
                        information = createDisposition == disposition::Supersede ? created::Superseded : created::Overwritten;
                    }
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
                    fail(files.Status(ParentOf(path.Relative)) ? status::ObjectNameNotFound : status::ObjectPathNotFound);
                    return;
                }
                if (device.IsReadOnly())
                {
                    fail(status::MediaWriteProtected);
                    return;
                }
                if (!files.Status(ParentOf(path.Relative)))
                {
                    fail(status::ObjectPathNotFound);
                    return;
                }
                if (wantsDirectory)
                {
                    if (auto made = files.MakeDirectory(path.Relative); !made)
                    {
                        fail(StatusOf(made.error()));
                        return;
                    }
                }
                else
                {
                    auto opened = files.Open(path.Relative, host::OpenMode::New, true, false);
                    if (!opened)
                    {
                        fail(StatusOf(opened.error()));
                        return;
                    }
                    file = std::move(*opened);
                }
                information = created::Created;
            }
        }

        const bjit::guest::Address body = pool.Allocate(sizeof(layout::FILE_OBJECT));
        if (body == 0)
        {
            fail(status::InsufficientResources);
            return;
        }
        auto object = std::make_shared<FileObject>(pool, body, device, path.Relative, std::move(file), volume, (write || device.IsRaw()) && !device.IsReadOnly(), (options & option::SynchronousIO) != 0);
        object->DeletePending = (options & option::DeleteOnClose) != 0;
        bjit::guest::Store(handleOut, objects.Insert(std::move(object)));
        log.Print(LogCategory::Files, "{} {}{} → {}", information == created::Created ? "created" : "opened", *name, write ? " (write)" : "", files.Describe(path.Relative));
        StoreStatusBlock(statusBlock, status::Success, information);
        frame.SetResult(status::Success);
    }

    IOExports::TransferResult IOExports::TransferVolume(FileObject& file, bool write, std::uint64_t offset, bjit::guest::Address buffer, std::uint32_t length)
    {
        if (!write)
        {
            std::memset(bjit::guest::ToPointer<void>(buffer), 0, length);
            bjit::guest::WriteMarks::Note(buffer, length);
            return { status::Success, length, offset + length };
        }
        if (offset == 0 && length >= 4 && bjit::guest::Load<std::uint32_t>(buffer) == FATXSignature)
        {
            if (!file.GetDevice().Files->Format())
            {
                return { status::Unsuccessful, 0 };
            }
        }
        return { status::Success, length, offset + length };
    }

    IOExports::TransferResult IOExports::TransferNow(FileObject& file, bool write, std::uint64_t offset, bjit::guest::Address buffer, std::uint32_t length, bool appendToEnd)
    {
        if (file.IsVolume())
        {
            return TransferVolume(file, write, offset, buffer, length);
        }
        const VolumeFile& host = *file.GetFile();
        if (appendToEnd)
        {
            const auto current = host.GetStatus();
            if (!current)
            {
                return { StatusOf(current.error()), 0 };
            }
            offset = current->Size;
        }
        if (write)
        {
            const auto written = host.Write(offset, { bjit::guest::ToPointer<const std::byte>(buffer), length });
            if (!written)
            {
                return { StatusOf(written.error()), 0 };
            }
            return { status::Success, static_cast<std::uint32_t>(*written), offset + *written };
        }
        // The host's kernel writes title memory here, which only this reports.
        const auto read = host.Read(offset, { bjit::guest::ToPointer<std::byte>(buffer), length });
        if (!read)
        {
            return { StatusOf(read.error()), 0 };
        }
        bjit::guest::WriteMarks::Note(buffer, static_cast<std::uint32_t>(*read));
        if (file.GetDevice().IsRaw() && *read < length)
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

    void IOExports::Transfer(bjit::guest::CallFrame& frame, bool write)
    {
        const auto file = ReferenceFile(frame.GetArgument(0));
        if (!file)
        {
            frame.SetResult(status::InvalidHandle);
            return;
        }
        if (file->IsDirectory() || (file->IsVolume() && !file->IsSynchronous()))
        {
            frame.SetResult(status::InvalidDeviceRequest);
            return;
        }
        if (write && !file->CanWrite())
        {
            frame.SetResult(file->GetDevice().IsReadOnly() ? status::MediaWriteProtected : status::AccessDenied);
            return;
        }
        const auto completion = CompletionFor(frame, 1, 4);
        if (!completion)
        {
            frame.SetResult(status::InvalidHandle);
            return;
        }
        const bjit::guest::Address buffer = frame.GetArgument(5);
        const std::uint32_t length = frame.GetArgument(6);
        const bjit::guest::Address offsetIn = frame.GetArgument(7);
        const std::int64_t offset = offsetIn != 0 ? LoadInt64(offsetIn) : UseFilePosition;
        const bool appendToEnd = write && offset == WriteToEnd;
        const bool usePosition = offset == UseFilePosition;

        if (file->IsSynchronous())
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
                    start = file->GetPosition();
                }
                result = TransferNow(*file, write, static_cast<std::uint64_t>(start), buffer, length, appendToEnd);
                if (result.Status == status::Success)
                {
                    file->SetPosition(static_cast<std::int64_t>(result.End));
                }
            }
            Complete(*completion, *file, threads.GetCurrent(), result);
            frame.SetResult(result.Status);
            return;
        }
        if (usePosition || offset < WriteToEnd)
        {
            frame.SetResult(status::InvalidParameter);
            return;
        }

        StoreStatusBlock(completion->StatusBlock, status::Pending, 0);
        if (completion->Event)
        {
            dispatcher.ResetEvent(completion->Event->GetBody());
        }
        dispatcher.ResetEvent(file->GetWaitObject());
        KernelThread* const thread = threads.GetCurrent();
        std::shared_ptr<KernelThread> issuer = thread ? thread->shared_from_this() : nullptr;
        queue.Submit([this, file, issuer = std::move(issuer), completion = *completion, write, start = appendToEnd ? 0 : offset, buffer, length, appendToEnd]
        {
            const TransferResult result = TransferNow(*file, write, static_cast<std::uint64_t>(start), buffer, length, appendToEnd);
            Complete(completion, *file, issuer.get(), result);
        });
        frame.SetResult(status::Pending);
    }

    std::uint32_t IOExports::QueryInformation(FileObject& file, bjit::guest::Address out, std::uint32_t length, std::uint32_t informationClass, std::uint32_t& written)
    {
        if (informationClass == information::Position)
        {
            std::scoped_lock lock(file.Mutex);
            return StoreInformation(out, length, file.GetPosition(), written);
        }
        if (informationClass == information::Mode)
        {
            return StoreInformation(out, length, file.IsSynchronous() ? 0x20u : 0u, written);
        }
        if (informationClass == information::Alignment || informationClass == information::EA)
        {
            return StoreInformation(out, length, 0u, written);
        }
        if (informationClass == information::Internal)
        {
            // The same for each name of the file, as its case does not matter.
            std::string key = file.GetDevice().Name + '\\' + file.GetRelativePath();
            std::ranges::transform(key, key.begin(), [](unsigned char c)
            {
                return static_cast<char>(c >= 'A' && c <= 'Z' ? c + 32 : c);
            });
            return StoreInformation(out, length, static_cast<std::uint64_t>(std::hash<std::string>{}(key)), written);
        }
        if (file.IsVolume())
        {
            return status::InvalidParameter;
        }
        const auto current = file.GetFile() ? file.GetFile()->GetStatus() : file.GetDevice().Files->Status(file.GetRelativePath());
        if (!current)
        {
            return StatusOf(current.error());
        }
        const auto open = NetworkOpenOf(*current, file.GetDevice());
        switch (informationClass)
        {
        case information::Basic:
            return StoreInformation(out, length, layout::FileBasicInformation{ open.CreationTime, open.LastAccessTime, open.LastWriteTime, open.ChangeTime, open.FileAttributes, 0 }, written);
        case information::Standard:
            return StoreInformation(out, length, layout::FileStandardInformation{ open.AllocationSize, open.EndOfFile, 1, static_cast<std::uint8_t>(file.DeletePending), static_cast<std::uint8_t>(current->Directory), {} }, written);
        case information::NetworkOpen:
            return StoreInformation(out, length, open, written);
        default:
            return status::InvalidInfoClass;
        }
    }

    std::uint32_t IOExports::SetInformation(FileObject& file, bjit::guest::Address in, std::uint32_t length, std::uint32_t informationClass)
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
            const std::int64_t position = LoadInt64(in);
            if (position < 0)
            {
                return status::InvalidParameter;
            }
            std::scoped_lock lock(file.Mutex);
            file.SetPosition(position);
            return status::Success;
        }
        if (informationClass == information::Basic)
        {
            // Times and attributes are the host's.
            return need(sizeof(layout::FileBasicInformation)) ? status::Success : status::InfoLengthMismatch;
        }
        if (file.GetDevice().IsReadOnly())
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
            if (file.IsDirectory() && file.GetDevice().Files->List(file.GetRelativePath()).value_or(std::vector<host::DirectoryEntry>{}).size() != 0)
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
            if (!file.GetFile())
            {
                return status::InvalidParameter;
            }
            if (informationClass == information::Allocation)
            {
                // Allocation is the host's; only shrinking below the end changes the file.
                const auto current = file.GetFile()->GetStatus();
                if (!current || std::uint64_t(LoadInt64(in)) >= current->Size)
                {
                    return status::Success;
                }
            }
            const auto resized = file.GetFile()->Resize(static_cast<std::uint64_t>(LoadInt64(in)));
            return resized ? status::Success : StatusOf(resized.error());
        }
        case information::Rename: {
            // FILE_RENAME_INFORMATION: ReplaceIfExists, RootDirectory, then the new name.
            if (!need(0x10))
            {
                return status::InfoLengthMismatch;
            }
            const bool replace = bjit::guest::Load<std::uint8_t>(in) != 0;
            const auto resolved = ResolveName(ReadANSIString(in + 8), bjit::guest::Load<std::uint32_t>(in + 4));
            if (const auto* error = std::get_if<std::uint32_t>(&resolved))
            {
                return *error;
            }
            const auto& target = std::get<ObjectNamespace::DevicePath>(resolved);
            if (target.Drive != &file.GetDevice())
            {
                return status::NotSupported;
            }
            std::scoped_lock lock(file.Mutex);
            if (const auto renamed = file.GetDevice().Files->Rename(file.GetRelativePath(), target.Relative, replace); !renamed)
            {
                return StatusOf(renamed.error());
            }
            file.Moved(target.Relative);
            return status::Success;
        }
        default:
            return status::InvalidInfoClass;
        }
    }

    std::uint32_t IOExports::QueryVolume(FileObject& file, bjit::guest::Address out, std::uint32_t length, std::uint32_t informationClass, std::uint32_t& written)
    {
        const Device& device = file.GetDevice();
        const std::uint32_t sector = device.GetSectorSize();
        const std::uint32_t clusterSectors = device.IsReadOnly() ? 1 : ClusterSectors;
        const std::uint64_t cluster = std::uint64_t(sector) * clusterSectors;
        std::uint64_t capacity = 0;
        std::uint64_t available = 0;
        if (informationClass == volume::Size || informationClass == volume::FullSize)
        {
            const auto space = device.Files->GetSpace();
            if (!space)
            {
                return StatusOf(space.error());
            }
            capacity = std::min(space->Capacity, MaximumPartitionSize);
            available = device.IsReadOnly() ? 0 : std::min(space->Available, capacity);
        }
        switch (informationClass)
        {
        case volume::Size:
            return StoreInformation(out, length, layout::FileFsSizeInformation{ std::int64_t(capacity / cluster), std::int64_t(available / cluster), clusterSectors, sector }, written);
        case volume::FullSize:
            return StoreInformation(out, length, layout::FileFsFullSizeInformation{ std::int64_t(capacity / cluster), std::int64_t(available / cluster), std::int64_t(available / cluster), clusterSectors, sector }, written);
        case volume::Device: {
            const std::uint32_t values[2] = { bjit::guest::Load<std::uint8_t>(device.Object + static_cast<bjit::guest::Address>(offsetof(layout::DEVICE_OBJECT, DeviceType))), device.IsReadOnly() ? 0x3u : 0u };
            return StoreInformation(out, length, values, written);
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

            return StoreInformation(out, length, VolumeInformation{ 0, 0x12345678 + device.Partition, 0, 0, {} }, written);
        }
        case volume::Attribute: {
            // FILE_FS_ATTRIBUTE_INFORMATION, with an 8-bit file system name.
            const std::string_view name = device.IsReadOnly() ? "UDF" : "FATX";
            if (length < 12 + name.size())
            {
                return status::BufferOverflow;
            }
            bjit::guest::Store<std::uint32_t>(out, 0);
            bjit::guest::Store<std::uint32_t>(out + 4, MaximumNameLength);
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

    std::uint32_t IOExports::QueryDirectory(FileObject& file, bjit::guest::Address out, std::uint32_t length, std::uint32_t informationClass, bjit::guest::Address mask, bool restart, std::uint32_t& written)
    {
        if (!file.IsDirectory())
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
            auto listing = file.GetDevice().Files->List(file.GetRelativePath());
            if (!listing)
            {
                return StatusOf(listing.error());
            }
            file.Listing = std::move(*listing);
            file.NextEntry = 0;
            // A restart without a mask keeps the first one.
            if (mask != 0)
            {
                file.Mask = ReadANSIString(mask);
            }
            if (file.Mask.empty())
            {
                file.Mask = "*";
            }
        }
        const std::vector<host::DirectoryEntry>& entries = *file.Listing;
        while (file.NextEntry < entries.size() && !Matches(entries[file.NextEntry].Name, file.Mask))
        {
            file.NextEntry++;
        }
        if (file.NextEntry == entries.size())
        {
            return first ? status::NoSuchFile : status::NoMoreFiles;
        }
        const host::DirectoryEntry& entry = entries[file.NextEntry];
        const auto open = NetworkOpenOf(entry.Status, file.GetDevice());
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

    std::uint32_t IOExports::DeviceControl(FileObject& file, std::uint32_t code, bjit::guest::Address out, std::uint32_t length, std::uint32_t& written)
    {
        const Device& device = file.GetDevice();
        std::uint64_t capacity = MaximumPartitionSize;
        if (const auto space = device.Files->GetSpace())
        {
            capacity = std::min(space->Capacity, MaximumPartitionSize);
        }
        switch (code)
        {
        case control::DiskGetDriveGeometry:
        case control::CDROMGetDriveGeometry: {
            // Fixed media, with the capacity as one track per cylinder.
            const std::uint32_t sectorsPerTrack = 1;
            return StoreInformation(out, length, layout::DiskGeometry{ std::int64_t(capacity / device.GetSectorSize()), device.IsReadOnly() ? 11u : 12u, 1, sectorsPerTrack, device.GetSectorSize() }, written);
        }
        case control::DiskGetPartitionInfo:
            if (device.Kind != DeviceKind::Partition)
            {
                return status::InvalidDeviceRequest;
            }
            return StoreInformation(out, length, layout::PartitionInformation{ 0, std::int64_t(capacity), 0, device.Partition, 0x0E, 0, 1, 0 }, written);
        default:
            return status::InvalidDeviceRequest;
        }
    }

    void IOExports::Bind(ExportTable& exports)
    {
        using bjit::guest::CallFrame;
        using bjit::guest::CallingConvention;

        exports.Bind(ordinal::NtCreateFile, CallingConvention::Stdcall, 9, [this](CallFrame& frame)
        {
            CreateFileObject(frame, frame.GetArgument(7), frame.GetArgument(8));
        });
        // NTSTATUS NtOpenFile(PHANDLE FileHandle, ACCESS_MASK DesiredAccess, POBJECT_ATTRIBUTES
        //     ObjectAttributes, PIO_STATUS_BLOCK IoStatusBlock, ULONG ShareAccess, ULONG OpenOptions)
        exports.Bind(ordinal::NtOpenFile, CallingConvention::Stdcall, 6, [this](CallFrame& frame)
        {
            CreateFileObject(frame, disposition::Open, frame.GetArgument(5));
        });
        exports.Bind(ordinal::NtReadFile, CallingConvention::Stdcall, 8, [this](CallFrame& frame)
        {
            Transfer(frame, false);
        });
        exports.Bind(ordinal::NtWriteFile, CallingConvention::Stdcall, 8, [this](CallFrame& frame)
        {
            Transfer(frame, true);
        });

        // NTSTATUS NtQueryInformationFile(HANDLE FileHandle, PIO_STATUS_BLOCK IoStatusBlock,
        //     PVOID FileInformation, ULONG Length, FILE_INFORMATION_CLASS FileInformationClass)
        exports.Bind(ordinal::NtQueryInformationFile, CallingConvention::Stdcall, 5, [this](CallFrame& frame)
        {
            const auto file = ReferenceFile(frame.GetArgument(0));
            if (!file)
            {
                frame.SetResult(status::InvalidHandle);
                return;
            }
            std::uint32_t written = 0;
            const std::uint32_t result = QueryInformation(*file, frame.GetArgument(2), frame.GetArgument(3), frame.GetArgument(4), written);
            StoreStatusBlock(frame.GetArgument(1), result, written);
            frame.SetResult(result);
        });
        // NTSTATUS NtSetInformationFile(HANDLE FileHandle, PIO_STATUS_BLOCK IoStatusBlock,
        //     PVOID FileInformation, ULONG Length, FILE_INFORMATION_CLASS FileInformationClass)
        exports.Bind(ordinal::NtSetInformationFile, CallingConvention::Stdcall, 5, [this](CallFrame& frame)
        {
            const auto file = ReferenceFile(frame.GetArgument(0));
            if (!file)
            {
                frame.SetResult(status::InvalidHandle);
                return;
            }
            const std::uint32_t result = SetInformation(*file, frame.GetArgument(2), frame.GetArgument(3), frame.GetArgument(4));
            StoreStatusBlock(frame.GetArgument(1), result, 0);
            frame.SetResult(result);
        });
        // NTSTATUS NtQueryVolumeInformationFile(HANDLE FileHandle, PIO_STATUS_BLOCK
        //     IoStatusBlock, PVOID FsInformation, ULONG Length, FS_INFORMATION_CLASS FsInformationClass)
        exports.Bind(ordinal::NtQueryVolumeInformationFile, CallingConvention::Stdcall, 5, [this](CallFrame& frame)
        {
            const auto file = ReferenceFile(frame.GetArgument(0));
            if (!file)
            {
                frame.SetResult(status::InvalidHandle);
                return;
            }
            std::uint32_t written = 0;
            const std::uint32_t result = QueryVolume(*file, frame.GetArgument(2), frame.GetArgument(3), frame.GetArgument(4), written);
            StoreStatusBlock(frame.GetArgument(1), result, written);
            frame.SetResult(result);
        });
        // NTSTATUS NtQueryFullAttributesFile(POBJECT_ATTRIBUTES ObjectAttributes,
        //     PFILE_NETWORK_OPEN_INFORMATION FileInformation)
        exports.Bind(ordinal::NtQueryFullAttributesFile, CallingConvention::Stdcall, 2, [this](CallFrame& frame)
        {
            const bjit::guest::Address attributes = frame.GetArgument(0);
            const auto name = ObjectName(attributes);
            if (!name)
            {
                frame.SetResult(status::ObjectNameInvalid);
                return;
            }
            const auto resolved = ResolveName(*name, bjit::guest::Load<layout::OBJECT_ATTRIBUTES>(attributes).RootDirectory);
            if (const auto* error = std::get_if<std::uint32_t>(&resolved))
            {
                frame.SetResult(*error);
                return;
            }
            const auto& path = std::get<ObjectNamespace::DevicePath>(resolved);
            const auto current = path.Drive->Files->Status(path.Relative);
            if (!current)
            {
                frame.SetResult(StatusOf(current.error()));
                return;
            }
            bjit::guest::Store(frame.GetArgument(1), NetworkOpenOf(*current, *path.Drive));
            frame.SetResult(status::Success);
        });
        // NTSTATUS NtQueryDirectoryFile(HANDLE FileHandle, HANDLE Event, PIO_APC_ROUTINE
        //     ApcRoutine, PVOID ApcContext, PIO_STATUS_BLOCK IoStatusBlock, PVOID FileInformation,
        //     ULONG Length, FILE_INFORMATION_CLASS FileInformationClass, POBJECT_STRING
        //     FileName, BOOLEAN RestartScan)
        exports.Bind(ordinal::NtQueryDirectoryFile, CallingConvention::Stdcall, 10, [this](CallFrame& frame)
        {
            const auto file = ReferenceFile(frame.GetArgument(0));
            const auto completion = CompletionFor(frame, 1, 4);
            if (!file || !completion)
            {
                frame.SetResult(status::InvalidHandle);
                return;
            }
            std::uint32_t written = 0;
            const std::uint32_t result = QueryDirectory(*file, frame.GetArgument(5), frame.GetArgument(6), frame.GetArgument(7), frame.GetArgument(8), IsTrue(frame.GetArgument(9)), written);
            Complete(*completion, *file, threads.GetCurrent(), { result, written });
            frame.SetResult(result);
        });
        // NTSTATUS NtFlushBuffersFile(HANDLE FileHandle, PIO_STATUS_BLOCK IoStatusBlock)
        exports.Bind(ordinal::NtFlushBuffersFile, CallingConvention::Stdcall, 2, [this](CallFrame& frame)
        {
            const auto file = ReferenceFile(frame.GetArgument(0));
            if (!file)
            {
                frame.SetResult(status::InvalidHandle);
                return;
            }
            std::uint32_t result = status::Success;
            if (file->GetFile() && file->CanWrite())
            {
                const auto flushed = file->GetFile()->Flush();
                result = flushed ? status::Success : StatusOf(flushed.error());
            }
            StoreStatusBlock(frame.GetArgument(1), result, 0);
            frame.SetResult(result);
        });
        // NTSTATUS NtFsControlFile(HANDLE FileHandle, HANDLE Event, PIO_APC_ROUTINE ApcRoutine,
        //     PVOID ApcContext, PIO_STATUS_BLOCK IoStatusBlock, ULONG FsControlCode, PVOID
        //     InputBuffer, ULONG InputBufferLength, PVOID OutputBuffer, ULONG OutputBufferLength),
        //     and NtDeviceIoControlFile with the same parameters.
        exports.Bind(ordinal::NtFsControlFile, CallingConvention::Stdcall, 10, [this](CallFrame& frame)
        {
            const auto file = ReferenceFile(frame.GetArgument(0));
            const auto completion = CompletionFor(frame, 1, 4);
            if (!file || !completion)
            {
                frame.SetResult(status::InvalidHandle);
                return;
            }
            // Volumes stay mounted: the host owns them.
            const std::uint32_t result = frame.GetArgument(5) == control::DismountVolume ? status::Success : status::InvalidDeviceRequest;
            Complete(*completion, *file, threads.GetCurrent(), { result, 0 });
            frame.SetResult(result);
        });
        exports.Bind(ordinal::NtDeviceIoControlFile, CallingConvention::Stdcall, 10, [this](CallFrame& frame)
        {
            const auto file = ReferenceFile(frame.GetArgument(0));
            const auto completion = CompletionFor(frame, 1, 4);
            if (!file || !completion)
            {
                frame.SetResult(status::InvalidHandle);
                return;
            }
            std::uint32_t written = 0;
            const std::uint32_t result = DeviceControl(*file, frame.GetArgument(5), frame.GetArgument(8), frame.GetArgument(9), written);
            Complete(*completion, *file, threads.GetCurrent(), { result, written });
            frame.SetResult(result);
        });

        // NTSTATUS IoCreateSymbolicLink(POBJECT_STRING SymbolicLinkName, POBJECT_STRING DeviceName)
        exports.Bind(ordinal::IoCreateSymbolicLink, CallingConvention::Stdcall, 2, [this](CallFrame& frame)
        {
            frame.SetResult(names.CreateLink(ReadANSIString(frame.GetArgument(0)), ReadANSIString(frame.GetArgument(1))));
        });
        // NTSTATUS IoDeleteSymbolicLink(POBJECT_STRING SymbolicLinkName)
        exports.Bind(ordinal::IoDeleteSymbolicLink, CallingConvention::Stdcall, 1, [this](CallFrame& frame)
        {
            frame.SetResult(names.DeleteLink(ReadANSIString(frame.GetArgument(0))));
        });
        // NTSTATUS NtOpenSymbolicLinkObject(PHANDLE LinkHandle, POBJECT_ATTRIBUTES ObjectAttributes)
        exports.Bind(ordinal::NtOpenSymbolicLinkObject, CallingConvention::Stdcall, 2, [this](CallFrame& frame)
        {
            const auto name = ObjectName(frame.GetArgument(1));
            if (!name)
            {
                frame.SetResult(status::ObjectNameInvalid);
                return;
            }
            const bjit::guest::Address attributes = frame.GetArgument(1);
            const bool dosDevices = bjit::guest::Load<layout::OBJECT_ATTRIBUTES>(attributes).RootDirectory == DosDevicesDirectory;
            auto target = names.LinkTarget(dosDevices ? std::string("\\??\\").append(*name) : *name);
            if (!target)
            {
                frame.SetResult(status::ObjectNameNotFound);
                return;
            }
            const bjit::guest::Address body = pool.Allocate(SymbolicLinkObject::BodySize);
            if (body == 0)
            {
                frame.SetResult(status::InsufficientResources);
                return;
            }
            bjit::guest::Store(frame.GetArgument(0), objects.Insert(std::make_shared<SymbolicLinkObject>(pool, body, std::move(*target))));
            frame.SetResult(status::Success);
        });
        // NTSTATUS NtQuerySymbolicLinkObject(HANDLE LinkHandle, POBJECT_STRING LinkTarget,
        //     PULONG ReturnedLength)
        exports.Bind(ordinal::NtQuerySymbolicLinkObject, CallingConvention::Stdcall, 3, [this](CallFrame& frame)
        {
            const auto object = objects.Reference(frame.GetArgument(0));
            if (!object || object->GetType() != ObjectType::SymbolicLink)
            {
                frame.SetResult(object ? status::ObjectTypeMismatch : status::InvalidHandle);
                return;
            }
            const std::string& target = static_cast<const SymbolicLinkObject&>(*object).GetTarget();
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
        exports.Bind(ordinal::IofCompleteRequest, CallingConvention::Fastcall, 2, [](CallFrame&)
        {
        });
    }
}
