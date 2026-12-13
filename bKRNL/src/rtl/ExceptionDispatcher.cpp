#include "rtl/ExceptionDispatcher.hpp"

#include "threads/ThreadLayout.hpp"

#include <array>
#include <cstddef>
#include <format>

namespace bkrnl
{
    namespace layout
    {
        /// EXCEPTION_RECORD: what an exception is and where it happened.
        struct EXCEPTION_RECORD
        {
            std::uint32_t ExceptionCode;            ///< The exception's NTSTATUS.
            std::uint32_t ExceptionFlags;           ///< EXCEPTION_NONCONTINUABLE and the unwind flags.
            Address ExceptionRecord;                ///< The record of the exception it nests in, or 0.
            Address ExceptionAddress;               ///< Where it happened.
            std::uint32_t NumberParameters;         ///< The ExceptionInformation entries used.
            std::uint32_t ExceptionInformation[15]; ///< The exception's parameters.
        };

        static_assert(sizeof(EXCEPTION_RECORD) == 0x50);

        /// CONTEXT on the Xbox: the flags, the FXSAVE area with the NPX state, then the
        /// integer registers.
        ///
        /// @note The integer registers start at 0x208, and the whole is 0x238 bytes.
        struct CONTEXT
        {
            std::uint32_t ContextFlags;    ///< Which parts the context holds.
            std::uint8_t FloatSave[0x204]; ///< The FXSAVE area and NPX state; the kernel leaves it zero.
            std::uint32_t Edi;             ///< EDI.
            std::uint32_t Esi;             ///< ESI.
            std::uint32_t Ebx;             ///< EBX.
            std::uint32_t Edx;             ///< EDX.
            std::uint32_t Ecx;             ///< ECX.
            std::uint32_t Eax;             ///< EAX.
            std::uint32_t Ebp;             ///< EBP.
            Address Eip;                   ///< EIP.
            std::uint32_t SegCs;           ///< CS; the kernel leaves it zero.
            std::uint32_t EFlags;          ///< EFLAGS; the kernel leaves it zero.
            std::uint32_t Esp;             ///< ESP.
            std::uint32_t SegSs;           ///< SS; the kernel leaves it zero.
        };

        static_assert(offsetof(CONTEXT, Edi) == 0x208);
        static_assert(sizeof(CONTEXT) == 0x238);

        /// EXCEPTION_REGISTRATION_RECORD: a handler on the thread's chain, linked from
        /// FS:[0].
        struct ExceptionRegistration
        {
            Address Next;    ///< The next record, or EndOfExceptionList.
            Address Handler; ///< The handler, called with four stack arguments.
        };
    }

    namespace
    {
        /// The export ordinals of the functions bound here, by the kernel's names for them.
        namespace ordinal
        {
            constexpr std::uint32_t RtlRaiseException = 302; ///< RtlRaiseException's export ordinal.
            constexpr std::uint32_t RtlUnwind = 312;         ///< RtlUnwind's export ordinal.
        }

        /// EXCEPTION_DISPOSITION: what a handler returns.
        namespace disposition
        {
            constexpr std::uint32_t ContinueExecution = 0; ///< Resume where the context says.
            constexpr std::uint32_t ContinueSearch = 1;    ///< Try the next handler.
            constexpr std::uint32_t NestedException = 2;   ///< An exception raised in a handler.
            constexpr std::uint32_t CollidedUnwind = 3;    ///< An unwind ran into another.
        }

        constexpr std::uint32_t NonContinuable = 0x01;     ///< EXCEPTION_NONCONTINUABLE.
        constexpr std::uint32_t Unwinding = 0x02;          ///< EXCEPTION_UNWINDING.
        constexpr std::uint32_t ExitUnwind = 0x04;         ///< EXCEPTION_EXIT_UNWIND: an unwind without a target frame.
        constexpr std::uint32_t StatusUnwind = 0xC0000027; ///< STATUS_UNWIND, for the record RtlUnwind makes.
        constexpr std::uint32_t ContextFull = 0x00010007;  ///< CONTEXT_FULL: control, integer and segment registers.
        constexpr std::uint32_t StackArguments = 4;        ///< The arguments a handler takes.

        /// The scratch a dispatch keeps on the title stack, below the caller's frame.
        struct Scratch
        {
            layout::CONTEXT Context;         ///< The context handlers receive.
            layout::EXCEPTION_RECORD Record; ///< A record, where the caller gave none.
            /// The dispatcher context, through which handlers report the frame a nested
            /// dispatch reached.
            bjit::guest::Address DispatcherContext;
        };

        /// @param thread A thread.
        /// @return The guest address of its KPCR's NtTib.ExceptionList, FS:[0].
        bjit::guest::Address ExceptionListOf(const KernelThread& thread)
        {
            return thread.GetKPCR() + static_cast<bjit::guest::Address>(offsetof(layout::KPCR, NtTib.ExceptionList));
        }

        /// The caller's registers as they will be when the export returns.
        ///
        /// @param frame The export's call.
        /// @param argumentCount The stack arguments the export pops, stdcall.
        /// @return The context, with the integer and control registers.
        layout::CONTEXT ContextOf(bjit::guest::CallFrame& frame, std::uint32_t argumentCount)
        {
            layout::CONTEXT context{};
            context.ContextFlags = ContextFull;
            context.Edi = frame.GetRegister(bjit::guest::Register::EDI);
            context.Esi = frame.GetRegister(bjit::guest::Register::ESI);
            context.Ebx = frame.GetRegister(bjit::guest::Register::EBX);
            context.Edx = frame.GetRegister(bjit::guest::Register::EDX);
            context.Ecx = frame.GetRegister(bjit::guest::Register::ECX);
            context.Eax = frame.GetRegister(bjit::guest::Register::EAX);
            context.Ebp = frame.GetRegister(bjit::guest::Register::EBP);
            context.Eip = frame.GetReturnAddress();
            context.Esp = frame.GetRegister(bjit::guest::Register::ESP) + 4 + argumentCount * 4;
            return context;
        }

        /// Places the scratch below the stack pointer, 16-byte aligned, and moves the stack
        /// pointer below it, so that handlers called on this thread leave it alone.
        ///
        /// @param frame The export's call, whose ESP moves.
        /// @return The scratch's guest address.
        bjit::guest::Address ReserveScratch(bjit::guest::CallFrame& frame)
        {
            std::uint32_t& esp = frame.GetRegister(bjit::guest::Register::ESP);
            const bjit::guest::Address scratch = (esp - sizeof(Scratch)) & ~15u;
            esp = scratch - 16;
            return scratch;
        }
    }

    void ExceptionDispatcher::Fail(bjit::guest::CallFrame& frame, bjit::guest::Address record, std::string_view reason)
    {
        const auto fields = bjit::guest::Load<layout::EXCEPTION_RECORD>(record);
        log.Write(LogCategory::Diagnostics, std::format("{}: exception {:#010x} at {:#010x}", reason, fields.ExceptionCode, fields.ExceptionAddress));
        machine.RequestStop();
        frame.ExitThread();
    }

    void ExceptionDispatcher::Raise(bjit::guest::CallFrame& frame)
    {
        KernelThread& thread = *threads.GetCurrent();
        const bjit::guest::Address record = frame.GetArgument(0);
        const std::uint32_t callerESP = frame.GetRegister(bjit::guest::Register::ESP);
        const layout::CONTEXT context = ContextOf(frame, 1);
        const bjit::guest::Address scratch = ReserveScratch(frame);
        const bjit::guest::Address contextAddress = scratch + static_cast<bjit::guest::Address>(offsetof(Scratch, Context));
        bjit::guest::Store(contextAddress, context);

        bjit::guest::Address registration = bjit::guest::Load<bjit::guest::Address>(ExceptionListOf(thread));
        while (registration != layout::EndOfExceptionList)
        {
            const auto entry = bjit::guest::Load<layout::ExceptionRegistration>(registration);
            const bjit::guest::Address dispatcherContext = scratch + static_cast<bjit::guest::Address>(offsetof(Scratch, DispatcherContext));
            bjit::guest::Store<bjit::guest::Address>(dispatcherContext, 0);
            const std::array<std::uint32_t, StackArguments> arguments = { record, registration, contextAddress, dispatcherContext };
            const bjit::guest::CallResult result = frame.Call(entry.Handler, arguments);
            if (result.Status != bjit::guest::CallStatus::Returned)
            {
                return;
            }
            if (result.EAX == disposition::ContinueExecution)
            {
                frame.GetRegister(bjit::guest::Register::ESP) = callerESP;
                if (bjit::guest::Load<std::uint32_t>(record + static_cast<bjit::guest::Address>(offsetof(layout::EXCEPTION_RECORD, ExceptionFlags))) & NonContinuable)
                {
                    Fail(frame, record, "A handler continued a noncontinuable exception");
                    return;
                }
                const auto resumed = bjit::guest::Load<layout::CONTEXT>(contextAddress);
                if (resumed.Eip != context.Eip || resumed.Esp != context.Esp)
                {
                    // Resuming elsewhere needs the machine to redirect the thread.
                    Fail(frame, record, "A handler resumed at another address");
                    return;
                }
                frame.GetRegister(bjit::guest::Register::EDI) = resumed.Edi;
                frame.GetRegister(bjit::guest::Register::ESI) = resumed.Esi;
                frame.GetRegister(bjit::guest::Register::EBX) = resumed.Ebx;
                frame.GetRegister(bjit::guest::Register::EDX) = resumed.Edx;
                frame.GetRegister(bjit::guest::Register::ECX) = resumed.Ecx;
                frame.GetRegister(bjit::guest::Register::EBP) = resumed.Ebp;
                frame.SetResult(resumed.Eax);
                return;
            }
            if (result.EAX == disposition::NestedException)
            {
                // Continue past the frame the nested dispatch reached.
                const bjit::guest::Address reached = bjit::guest::Load<bjit::guest::Address>(dispatcherContext);
                registration = reached != 0 ? bjit::guest::Load<bjit::guest::Address>(reached) : entry.Next;
                continue;
            }
            registration = entry.Next;
        }
        frame.GetRegister(bjit::guest::Register::ESP) = callerESP;
        Fail(frame, record, "Unhandled exception");
    }

    void ExceptionDispatcher::Unwind(bjit::guest::CallFrame& frame)
    {
        KernelThread& thread = *threads.GetCurrent();
        const bjit::guest::Address target = frame.GetArgument(0);
        bjit::guest::Address record = frame.GetArgument(2);
        const std::uint32_t returnValue = frame.GetArgument(3);
        const std::uint32_t callerESP = frame.GetRegister(bjit::guest::Register::ESP);
        const layout::CONTEXT context = ContextOf(frame, 4);
        const bjit::guest::Address scratch = ReserveScratch(frame);
        const bjit::guest::Address contextAddress = scratch + static_cast<bjit::guest::Address>(offsetof(Scratch, Context));
        bjit::guest::Store(contextAddress, context);
        if (record == 0)
        {
            record = scratch + static_cast<bjit::guest::Address>(offsetof(Scratch, Record));
            bjit::guest::Store(record, layout::EXCEPTION_RECORD{ .ExceptionCode = StatusUnwind, .ExceptionFlags = 0, .ExceptionRecord = 0, .ExceptionAddress = frame.GetReturnAddress(), .NumberParameters = 0, .ExceptionInformation = {} });
        }
        const bjit::guest::Address flags = record + static_cast<bjit::guest::Address>(offsetof(layout::EXCEPTION_RECORD, ExceptionFlags));
        bjit::guest::Store(flags, bjit::guest::Load<std::uint32_t>(flags) | Unwinding | (target == 0 ? ExitUnwind : 0));

        const bjit::guest::Address list = ExceptionListOf(thread);
        bjit::guest::Address registration = bjit::guest::Load<bjit::guest::Address>(list);
        while (registration != layout::EndOfExceptionList && registration != target)
        {
            const auto entry = bjit::guest::Load<layout::ExceptionRegistration>(registration);
            const bjit::guest::Address dispatcherContext = scratch + static_cast<bjit::guest::Address>(offsetof(Scratch, DispatcherContext));
            bjit::guest::Store<bjit::guest::Address>(dispatcherContext, 0);
            const std::array<std::uint32_t, StackArguments> arguments = { record, registration, contextAddress, dispatcherContext };
            const bjit::guest::CallResult result = frame.Call(entry.Handler, arguments);
            if (result.Status != bjit::guest::CallStatus::Returned)
            {
                return;
            }
            bjit::guest::Address next = entry.Next;
            if (result.EAX == disposition::CollidedUnwind)
            {
                // Another unwind already passed this far: continue from where it got to.
                const bjit::guest::Address reached = bjit::guest::Load<bjit::guest::Address>(dispatcherContext);
                next = reached != 0 ? bjit::guest::Load<bjit::guest::Address>(reached) : entry.Next;
            }
            else if (result.EAX != disposition::ContinueSearch)
            {
                frame.GetRegister(bjit::guest::Register::ESP) = callerESP;
                Fail(frame, record, "A handler returned an invalid disposition while unwinding");
                return;
            }
            bjit::guest::Store(list, next);
            registration = next;
        }
        frame.GetRegister(bjit::guest::Register::ESP) = callerESP;
        frame.SetResult(returnValue);
    }

    void ExceptionDispatcher::Bind(ExportTable& exports)
    {
        exports.Bind(ordinal::RtlRaiseException, bjit::guest::CallingConvention::Stdcall, 1, [this](bjit::guest::CallFrame& frame)
        {
            Raise(frame);
        });
        exports.Bind(ordinal::RtlUnwind, bjit::guest::CallingConvention::Stdcall, 4, [this](bjit::guest::CallFrame& frame)
        {
            Unwind(frame);
        });
    }
}
