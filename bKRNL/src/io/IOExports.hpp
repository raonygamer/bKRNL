#pragma once

#include "Log.hpp"
#include "dispatch/Dispatcher.hpp"
#include "exports/ExportTable.hpp"
#include "io/FileObject.hpp"
#include "io/IOQueue.hpp"
#include "io/ObjectNamespace.hpp"
#include "memory/Pool.hpp"
#include "objects/ObjectManager.hpp"
#include "threads/ThreadManager.hpp"

#include <memory>

namespace bkrnl
{
    /// The IO manager's exports: opening, reading, writing and querying files on the title's
    /// devices, and the symbolic links that name them.
    ///
    /// Requests on files opened for synchronous IO complete before they return; others
    /// complete on the IO queue and signal the request's event, the file and the issuing
    /// thread's APC.
    class IOExports
    {
    public:
        /// Makes the IO manager, with an IO queue of two workers.
        ///
        /// @param objectNamespace The devices and symbolic links that names resolve to.
        /// @param objectManager The handle table open files go in.
        /// @param kernelDispatcher The dispatcher that signals completion events.
        /// @param threadManager The title's threads, which completion APCs go to.
        /// @param kernelPool The pool file and link object bodies come from.
        /// @param logSink Where opens and failures are logged.
        /// @note Each must outlive the IO manager.
        IOExports(ObjectNamespace& objectNamespace, ObjectManager& objectManager, Dispatcher& kernelDispatcher, ThreadManager& threadManager, Pool& kernelPool, const Log& logSink) :
            names(objectNamespace),
            objects(objectManager),
            dispatcher(kernelDispatcher),
            threads(threadManager),
            pool(kernelPool),
            log(logSink),
            queue(2)
        {
        }

        /// Binds the IO manager's exports in the kernel's export table.
        ///
        /// @param exports The export table.
        void Bind(ExportTable& exports);

    private:
        /// Where a request reports its completion.
        struct Completion
        {
            bjit::guest::Address StatusBlock;    ///< The IO_STATUS_BLOCK to store, or 0 for none.
            std::shared_ptr<KernelObject> Event; ///< The event to signal, or null for none.
            bjit::guest::Address APCRoutine;     ///< The APC to queue to the issuing thread, or 0.
            std::uint32_t APCContext;            ///< The APC's first argument.
        };

        /// How a transfer ended.
        struct TransferResult
        {
            std::uint32_t Status;      ///< Its NTSTATUS.
            std::uint32_t Information; ///< The bytes transferred.
            std::uint64_t End = 0;     ///< Where the transfer ended, for the file position.
        };

        /// References an open file by handle.
        ///
        /// @param handle The title's handle.
        /// @return The file, or null where @p handle is no file's.
        std::shared_ptr<FileObject> ReferenceFile(std::uint32_t handle) const;
        /// Resolves a name relative to a root directory handle.
        ///
        /// @param name The object name.
        /// @param rootHandle The directory's handle, DosDevicesDirectory for \\??, or zero for
        ///        none.
        /// @return The device path, or the NTSTATUS that says why it names no file:
        ///         InvalidHandle where @p rootHandle is no file's, else as
        ///         ObjectNamespace::Resolve fails.
        std::variant<ObjectNamespace::DevicePath, std::uint32_t> ResolveName(std::string_view name, std::uint32_t rootHandle) const;
        /// Reads where a request reports its completion: its status block, event and APC.
        ///
        /// @param frame The request's call.
        /// @param eventIndex The index of its Event argument, which ApcRoutine and ApcContext
        ///        follow.
        /// @param statusBlockIndex The index of its IoStatusBlock argument.
        /// @return Where it reports, or nothing when the event handle is given but is no
        ///         event's.
        std::optional<Completion> CompletionFor(bjit::guest::CallFrame& frame, std::uint32_t eventIndex, std::uint32_t statusBlockIndex) const;
        /// Reports a request's completion: stores its status block, signals its event and the
        /// file, and queues its APC to the issuing thread.
        ///
        /// @param completion Where it reports.
        /// @param file The file the request was on.
        /// @param thread The issuing thread, or null where it was no title thread; no APC is
        ///        queued then.
        /// @param result How it ended.
        void Complete(const Completion& completion, FileObject& file, KernelThread* thread, TransferResult result);

        /// Opens or creates a file, directory, volume or the disk, for NtCreateFile and
        /// NtOpenFile, and stores its handle.
        ///
        /// @p frame holds NtCreateFile's arguments, of which NtOpenFile has the first four:
        /// NTSTATUS NtCreateFile(PHANDLE FileHandle, ACCESS_MASK DesiredAccess,
        /// POBJECT_ATTRIBUTES ObjectAttributes, PIO_STATUS_BLOCK IoStatusBlock,
        /// PLARGE_INTEGER AllocationSize, ULONG FileAttributes, ULONG ShareAccess, ULONG
        /// CreateDisposition, ULONG CreateOptions).
        ///
        /// @param frame The call; its result is the NTSTATUS, which the status block holds
        ///        too, with what was done (FILE_OPENED, FILE_CREATED, ...) as its Information.
        /// @param disposition FILE_SUPERSEDE to FILE_OVERWRITE_IF.
        /// @param options FILE_ options: directory or not, synchronous IO, delete on close.
        void CreateFileObject(bjit::guest::CallFrame& frame, std::uint32_t disposition, std::uint32_t options);
        /// Reads or writes a file, for NtReadFile and NtWriteFile: at once on a file opened for
        /// synchronous IO, else on the IO queue, returning Pending.
        ///
        /// @p frame holds their arguments: NTSTATUS NtReadFile(HANDLE FileHandle, HANDLE
        /// Event, PIO_APC_ROUTINE ApcRoutine, PVOID ApcContext, PIO_STATUS_BLOCK
        /// IoStatusBlock, PVOID Buffer, ULONG Length, PLARGE_INTEGER ByteOffset), and
        /// NtWriteFile with the same parameters.
        ///
        /// @param frame The call; its result is the NTSTATUS: InvalidHandle,
        ///        InvalidDeviceRequest for a directory or an asynchronous volume, AccessDenied
        ///        or MediaWriteProtected for a write the file does not allow, InvalidParameter
        ///        for an asynchronous request without an offset.
        /// @param write Whether it writes.
        void Transfer(bjit::guest::CallFrame& frame, bool write);
        /// Reads or writes a partition's sectors.
        ///
        /// Its file system is its volume's, so sectors read as zeros and writes are dropped,
        /// except that writing a new FATX superblock formats it: the partition starts over
        /// empty, as the cache partitions do when a title claims one.
        ///
        /// @param file The partition's volume.
        /// @param write Whether it writes.
        /// @param offset Where on the partition it starts.
        /// @param buffer The title's buffer.
        /// @param length Its bytes.
        /// @return How it ended: all of it transferred, or Unsuccessful where formatting failed.
        TransferResult TransferVolume(FileObject& file, bool write, std::uint64_t offset, bjit::guest::Address buffer, std::uint32_t length);
        /// Carries out a read or write, on the calling thread.
        ///
        /// @param file The file, a regular file, the disk or a partition's volume.
        /// @param write Whether it writes.
        /// @param offset Where in the file it starts; ignored with @p appendToEnd.
        /// @param buffer The title's buffer.
        /// @param length Its bytes.
        /// @param appendToEnd Whether it starts at the file's end.
        /// @return How it ended: EndOfFile for a read at or past the end; the disk reads zeros
        ///         past its host file's end.
        TransferResult TransferNow(FileObject& file, bool write, std::uint64_t offset, bjit::guest::Address buffer, std::uint32_t length, bool appendToEnd);
        /// Queries a file, for NtQueryInformationFile.
        ///
        /// @param file The file.
        /// @param out The title's buffer.
        /// @param length Its bytes.
        /// @param informationClass The FILE_INFORMATION_CLASS.
        /// @param written Set to the bytes stored.
        /// @return The NTSTATUS: InfoLengthMismatch where @p length is short, InvalidInfoClass
        ///         for a class not implemented, InvalidParameter for a volume's file
        ///         information.
        std::uint32_t QueryInformation(FileObject& file, bjit::guest::Address out, std::uint32_t length, std::uint32_t informationClass, std::uint32_t& written);
        /// Changes a file, for NtSetInformationFile: its position, size, disposition or name.
        ///
        /// @param file The file.
        /// @param in The title's buffer.
        /// @param length Its bytes.
        /// @param informationClass The FILE_INFORMATION_CLASS.
        /// @return The NTSTATUS: InfoLengthMismatch where @p length is short,
        ///         MediaWriteProtected on the disc, NotSupported for a rename to another
        ///         device, InvalidInfoClass for a class not implemented.
        /// @note Times and attributes are the host's: FileBasicInformation succeeds without
        ///       changing them.
        std::uint32_t SetInformation(FileObject& file, bjit::guest::Address in, std::uint32_t length, std::uint32_t informationClass);
        /// Queries the volume a file is on, for NtQueryVolumeInformationFile.
        ///
        /// @param file The file.
        /// @param out The title's buffer.
        /// @param length Its bytes.
        /// @param informationClass The FS_INFORMATION_CLASS.
        /// @param written Set to the bytes stored.
        /// @return The NTSTATUS: InfoLengthMismatch or BufferOverflow where @p length is
        ///         short, InvalidInfoClass for a class not implemented.
        /// @note Sizes are capped at 8 GiB, and the disc reports no free space.
        std::uint32_t QueryVolume(FileObject& file, bjit::guest::Address out, std::uint32_t length, std::uint32_t informationClass, std::uint32_t& written);
        /// Gives the next entry of a directory that matches its mask, for NtQueryDirectoryFile.
        ///
        /// @param file The directory.
        /// @param out The title's buffer, for a FILE_DIRECTORY_INFORMATION and its name.
        /// @param length Its bytes.
        /// @param informationClass The FILE_INFORMATION_CLASS: only FileDirectoryInformation.
        /// @param mask The ANSI_STRING mask, or 0 to keep the first query's.
        /// @param restart Whether to list the directory again from its start.
        /// @param written Set to the bytes stored.
        /// @return The NTSTATUS: NoSuchFile where the first query matches nothing,
        ///         NoMoreFiles past the last match, BufferOverflow where the name was cut,
        ///         InvalidParameter for no directory.
        std::uint32_t QueryDirectory(FileObject& file, bjit::guest::Address out, std::uint32_t length, std::uint32_t informationClass, bjit::guest::Address mask, bool restart, std::uint32_t& written);
        /// Answers a device control request, for NtDeviceIoControlFile: drive geometry and
        /// partition information.
        ///
        /// @param file The file the request is on.
        /// @param code The IOCTL code.
        /// @param out The title's buffer.
        /// @param length Its bytes.
        /// @param written Set to the bytes stored.
        /// @return The NTSTATUS: InvalidDeviceRequest for a code not implemented, or partition
        ///         information off a partition.
        std::uint32_t DeviceControl(FileObject& file, std::uint32_t code, bjit::guest::Address out, std::uint32_t length, std::uint32_t& written);

        ObjectNamespace& names; ///< The devices and symbolic links.
        ObjectManager& objects; ///< The handle table.
        Dispatcher& dispatcher; ///< Signals completion events.
        ThreadManager& threads; ///< The title's threads.
        Pool& pool;             ///< Where object bodies come from.
        const Log& log;         ///< Where opens and failures are logged.
        IOQueue queue;          ///< Carries out asynchronous requests.
    };
}
