#pragma once

#include "memory/Pool.hpp"
#include "objects/KernelObject.hpp"

namespace bkrnl
{
    /// An object whose body the kernel allocates from pool, such as an event made by
    /// NtCreateEvent. The body goes back to the pool with the object.
    class PoolObject final : public KernelObject
    {
    public:
        /// Makes an object that owns its body.
        ///
        /// @param objectType Its kind.
        /// @param bodyAddress Its body, a block of @p kernelPool.
        /// @param kernelPool The pool the body came from, which must outlive the object.
        PoolObject(ObjectType objectType, bjit::guest::Address bodyAddress, Pool& kernelPool) noexcept :
            KernelObject(objectType, bodyAddress),
            pool(kernelPool)
        {
        }

        /// Frees the body to the pool.
        ~PoolObject() override
        {
            pool.Free(GetBody());
        }

    private:
        Pool& pool; ///< The pool the body came from.
    };
}
