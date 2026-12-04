#pragma once

#include <cstdint>

namespace bkrnl
{
    enum class ObjectType : std::uint8_t
    {
        Thread
    };

    // An object the title refers to by handle. Handles and running state hold it alive.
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

    protected:
        explicit KernelObject(ObjectType type) noexcept :
            m_Type(type)
        {
        }

    private:
        ObjectType m_Type;
    };
}
