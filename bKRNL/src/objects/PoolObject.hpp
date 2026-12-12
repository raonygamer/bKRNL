#pragma once

#include "memory/Pool.hpp"
#include "objects/KernelObject.hpp"

namespace bkrnl
{
    // An object whose body the kernel allocates from pool, such as an event made by
    // NtCreateEvent. The body goes back to the pool with the object.
    class PoolObject final : public KernelObject
    {
    public:
        PoolObject(ObjectType type, bjit::guest::Address body, Pool& pool) noexcept :
            KernelObject(type, body),
            m_Pool(pool)
        {
        }

        ~PoolObject() override
        {
            m_Pool.free(body());
        }

    private:
        Pool& m_Pool;
    };
}
