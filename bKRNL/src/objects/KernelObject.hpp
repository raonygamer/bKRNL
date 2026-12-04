#pragma once

#include <bjit/Memory.hpp>

#include <cstdint>

namespace bkrnl
{
    enum class ObjectType : std::uint8_t
    {
        Event,
        Semaphore,
        Mutant,
        Timer,
        Thread,
        File,
        SymbolicLink,
        Device,
        Directory,
        Count
    };

    // An object the title refers to by handle or by pointer. Its body is the structure in
    // title memory that pointers to it address, such as a KEVENT or an ETHREAD. Handles and
    // pointer references hold it alive.
    class KernelObject
    {
    public:
        virtual ~KernelObject() = default;
        KernelObject(const KernelObject&) = delete;
        KernelObject& operator=(const KernelObject&) = delete;

        ObjectType type() const noexcept
        {
            return m_Type;
        }

        bjit::Address body() const noexcept
        {
            return m_Body;
        }

        // Whether waits on it go through the dispatcher; others are always signaled.
        bool isDispatcherObject() const noexcept
        {
            return m_Type <= ObjectType::Thread;
        }

    protected:
        KernelObject(ObjectType type, bjit::Address body) noexcept :
            m_Type(type),
            m_Body(body)
        {
        }

        void setBody(bjit::Address body) noexcept
        {
            m_Body = body;
        }

    private:
        ObjectType m_Type;
        bjit::Address m_Body;
    };
}
