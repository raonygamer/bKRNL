#pragma once

#include <bjit/guest/Memory.hpp>

#include <cstdint>

namespace bkrnl
{
    /// The kinds of kernel object. Those up to Thread are dispatcher objects, whose bodies
    /// start with a DISPATCHER_HEADER titles can wait on.
    enum class ObjectType : std::uint8_t
    {
        Event,        ///< A KEVENT.
        Semaphore,    ///< A KSEMAPHORE.
        Mutant,       ///< A KMUTANT.
        Timer,        ///< A KTIMER.
        Thread,       ///< A thread, whose body is its ETHREAD.
        File,         ///< An open file, directory or volume.
        SymbolicLink, ///< A symbolic link in the object namespace.
        Device,       ///< A device.
        Directory,    ///< A directory of the object namespace.
        Count         ///< The number of kinds; no object has it.
    };

    /// An object the title refers to by handle or by pointer.
    ///
    /// Its body is the structure in title memory that pointers to it address, such as a KEVENT
    /// or an ETHREAD. Handles and pointer references hold it alive.
    class KernelObject
    {
    public:
        virtual ~KernelObject() = default;
        KernelObject(const KernelObject&) = delete;
        KernelObject& operator=(const KernelObject&) = delete;

        /// @return The object's kind.
        ObjectType GetType() const noexcept
        {
            return type;
        }

        /// @return The address of its body in title memory.
        bjit::guest::Address GetBody() const noexcept
        {
            return body;
        }

        /// @return Whether its body is a dispatcher object.
        bool IsDispatcherObject() const noexcept
        {
            return type <= ObjectType::Thread;
        }

        /// @return The dispatcher object a wait on it waits for, or zero when such waits are
        ///         always satisfied. By default its body, where that is a dispatcher object.
        virtual bjit::guest::Address GetWaitObject() const noexcept
        {
            return IsDispatcherObject() ? body : 0;
        }

    protected:
        /// Makes an object of a kind.
        ///
        /// @param objectType Its kind.
        /// @param bodyAddress Its body's address, or 0 where SetBody sets it later.
        KernelObject(ObjectType objectType, bjit::guest::Address bodyAddress) noexcept :
            type(objectType),
            body(bodyAddress)
        {
        }

        /// Sets the body's address, for objects whose body is placed after they are made.
        ///
        /// @param bodyAddress The body's address.
        void SetBody(bjit::guest::Address bodyAddress) noexcept
        {
            body = bodyAddress;
        }

    private:
        ObjectType type;           ///< The object's kind.
        bjit::guest::Address body; ///< Its body's address in title memory.
    };
}
