#pragma once

#include "memory/Pool.hpp"
#include "objects/KernelObject.hpp"

#include <string>

namespace bkrnl
{
    // An open symbolic link, as NtOpenSymbolicLinkObject returns it: its target at the time
    // it was opened. Its body is a small block from pool, which pointer references address.
    class SymbolicLinkObject final : public KernelObject
    {
    public:
        static constexpr std::uint32_t BodySize = 0x10;

        SymbolicLinkObject(Pool& pool, bjit::guest::Address body, std::string target) noexcept :
            KernelObject(ObjectType::SymbolicLink, body),
            m_Pool(pool),
            m_Target(std::move(target))
        {
        }

        ~SymbolicLinkObject() override
        {
            m_Pool.free(body());
        }

        const std::string& target() const noexcept
        {
            return m_Target;
        }

    private:
        Pool& m_Pool;
        std::string m_Target;
    };
}
