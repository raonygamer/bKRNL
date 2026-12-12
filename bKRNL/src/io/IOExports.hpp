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
    // The IO manager's exports: opening, reading, writing and querying files on the title's
    // devices, and the symbolic links that name them. Requests on files opened for
    // synchronous IO complete before they return; others complete on the IO queue and
    // signal the request's event, the file and the issuing thread's APC.
    class IOExports
    {
    public:
        IOExports(ObjectNamespace& names, ObjectManager& objects, Dispatcher& dispatcher, ThreadManager& threads, Pool& pool, const Log& log) :
            m_Names(names),
            m_Objects(objects),
            m_Dispatcher(dispatcher),
            m_Threads(threads),
            m_Pool(pool),
            m_Log(log),
            m_Queue(2)
        {
        }

        void bind(ExportTable& exports);

    private:
        // Where a request reports its completion.
        struct Completion
        {
            bjit::guest::Address StatusBlock;
            std::shared_ptr<KernelObject> Event;
            bjit::guest::Address APCRoutine;
            std::uint32_t APCContext;
        };

        struct TransferResult
        {
            std::uint32_t Status;
            std::uint32_t Information;
            // Where the transfer ended, for the file position.
            std::uint64_t End = 0;
        };

        std::shared_ptr<FileObject> referenceFile(std::uint32_t handle) const;
        // Resolves a name relative to a root directory handle, zero for none, or returns the
        // NTSTATUS that says why it names no file.
        std::variant<ObjectNamespace::DevicePath, std::uint32_t> resolveName(std::string_view name, std::uint32_t rootHandle) const;
        // Reads a request's event handle and APC: nothing when the event handle is invalid.
        std::optional<Completion> completionFor(bjit::guest::CallFrame& frame, std::uint32_t eventIndex, std::uint32_t statusBlockIndex) const;
        void complete(const Completion& completion, FileObject& file, KernelThread* thread, TransferResult result);

        void createFile(bjit::guest::CallFrame& frame, std::uint32_t disposition, std::uint32_t options);
        void transfer(bjit::guest::CallFrame& frame, bool write);
        TransferResult transferVolume(FileObject& file, bool write, std::uint64_t offset, bjit::guest::Address buffer, std::uint32_t length);
        TransferResult transferNow(FileObject& file, bool write, std::uint64_t offset, bjit::guest::Address buffer, std::uint32_t length, bool appendToEnd);
        std::uint32_t queryInformation(FileObject& file, bjit::guest::Address out, std::uint32_t length, std::uint32_t informationClass, std::uint32_t& written);
        std::uint32_t setInformation(FileObject& file, bjit::guest::Address in, std::uint32_t length, std::uint32_t informationClass);
        std::uint32_t queryVolume(FileObject& file, bjit::guest::Address out, std::uint32_t length, std::uint32_t informationClass, std::uint32_t& written);
        std::uint32_t queryDirectory(FileObject& file, bjit::guest::Address out, std::uint32_t length, std::uint32_t informationClass, bjit::guest::Address mask, bool restart, std::uint32_t& written);
        std::uint32_t deviceControl(FileObject& file, std::uint32_t code, bjit::guest::Address out, std::uint32_t length, std::uint32_t& written);

        ObjectNamespace& m_Names;
        ObjectManager& m_Objects;
        Dispatcher& m_Dispatcher;
        ThreadManager& m_Threads;
        Pool& m_Pool;
        const Log& m_Log;
        IOQueue m_Queue;
    };
}
