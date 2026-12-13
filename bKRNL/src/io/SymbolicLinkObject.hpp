#pragma once

#include "memory/Pool.hpp"
#include "objects/KernelObject.hpp"

#include <string>

namespace bkrnl
{
    /// An open symbolic link, as NtOpenSymbolicLinkObject returns it: its target at the time
    /// it was opened. Its body is a small block from pool, which pointer references address.
    class SymbolicLinkObject final : public KernelObject
    {
    public:
        /// The bytes of its body in pool.
        static constexpr std::uint32_t BodySize = 0x10;

        /// Makes the object over a body allocated from pool, which it frees when destroyed.
        ///
        /// @param kernelPool The pool the body came from.
        /// @param bodyAddress The body's guest address, BodySize bytes.
        /// @param linkTarget The link's target.
        SymbolicLinkObject(Pool& kernelPool, bjit::guest::Address bodyAddress, std::string linkTarget) noexcept :
            KernelObject(ObjectType::SymbolicLink, bodyAddress),
            pool(kernelPool),
            target(std::move(linkTarget))
        {
        }

        /// Frees the body to pool.
        ~SymbolicLinkObject() override
        {
            pool.Free(GetBody());
        }

        /// @return The link's target, as it was when the link was opened.
        const std::string& GetTarget() const noexcept
        {
            return target;
        }

    private:
        Pool& pool;         ///< The pool the body came from.
        std::string target; ///< The link's target.
    };
}
