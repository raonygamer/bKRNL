#include "rtl/ExceptionDispatcher.hpp"

#include "threads/ThreadLayout.hpp"

#include <array>
#include <cstddef>
#include <format>

namespace bkrnl
{
    namespace layout
    {
        struct EXCEPTION_RECORD
        {
            std::uint32_t ExceptionCode;
            std::uint32_t ExceptionFlags;
            Address ExceptionRecord;
            Address ExceptionAddress;
            std::uint32_t NumberParameters;
            std::uint32_t ExceptionInformation[15];
        };

        static_assert(sizeof(EXCEPTION_RECORD) == 0x50);

        // CONTEXT on the Xbox: the flags, the FXSAVE area with the NPX state, then the
        // integer registers.
        struct CONTEXT
        {
            std::uint32_t ContextFlags;
            std::uint8_t FloatSave[0x204];
            std::uint32_t Edi;
            std::uint32_t Esi;
            std::uint32_t Ebx;
            std::uint32_t Edx;
            std::uint32_t Ecx;
            std::uint32_t Eax;
            std::uint32_t Ebp;
            Address Eip;
            std::uint32_t SegCs;
            std::uint32_t EFlags;
            std::uint32_t Esp;
            std::uint32_t SegSs;
        };

        static_assert(offsetof(CONTEXT, Edi) == 0x208);
        static_assert(sizeof(CONTEXT) == 0x238);

        // EXCEPTION_REGISTRATION_RECORD, linked from FS:[0].
        struct ExceptionRegistration
        {
            Address Next;
            Address Handler;
        };
    }

    namespace
    {
        namespace ordinal
        {
            constexpr std::uint32_t RtlRaiseException = 302;
            constexpr std::uint32_t RtlUnwind = 312;
        }

        namespace disposition
        {
            constexpr std::uint32_t ContinueExecution = 0;
            constexpr std::uint32_t ContinueSearch = 1;
            constexpr std::uint32_t NestedException = 2;
            constexpr std::uint32_t CollidedUnwind = 3;
        }

        constexpr std::uint32_t s_NonContinuable = 0x01;
        constexpr std::uint32_t s_Unwinding = 0x02;
        constexpr std::uint32_t s_ExitUnwind = 0x04;
        constexpr std::uint32_t s_StatusUnwind = 0xC0000027;
        constexpr std::uint32_t s_ContextFull = 0x00010007;
        constexpr std::uint32_t s_StackArguments = 4;

        // The scratch a dispatch keeps on the title stack, below the caller's frame: the
        // context handlers receive, a record when the caller gave none, and the dispatcher
        // context, through which handlers report the frame a nested dispatch reached.
        struct Scratch
        {
            layout::CONTEXT Context;
            layout::EXCEPTION_RECORD Record;
            bjit::guest::Address DispatcherContext;
        };

        bjit::guest::Address exceptionListOf(const KernelThread& thread)
        {
            return thread.kpcr() + static_cast<bjit::guest::Address>(offsetof(layout::KPCR, NtTib.ExceptionList));
        }

        // The caller's registers as they will be when the export returns.
        layout::CONTEXT contextOf(bjit::guest::CallFrame& frame, std::uint32_t argumentCount)
        {
            layout::CONTEXT context{};
            context.ContextFlags = s_ContextFull;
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

        // Places the scratch below the stack pointer and moves the stack pointer below it, so
        // that handlers called on this thread leave it alone. Returns its address.
        bjit::guest::Address reserveScratch(bjit::guest::CallFrame& frame)
        {
            std::uint32_t& esp = frame.GetRegister(bjit::guest::Register::ESP);
            const bjit::guest::Address scratch = (esp - sizeof(Scratch)) & ~15u;
            esp = scratch - 16;
            return scratch;
        }
    }

    void ExceptionDispatcher::fail(bjit::guest::CallFrame& frame, bjit::guest::Address record, std::string_view reason)
    {
        const auto fields = bjit::guest::Load<layout::EXCEPTION_RECORD>(record);
        m_Log.write(LogCategory::Diagnostics, std::format("{}: exception {:#010x} at {:#010x}", reason, fields.ExceptionCode, fields.ExceptionAddress));
        m_Recompiler.RequestStop();
        frame.ExitThread();
    }

    // VOID RtlRaiseException(PEXCEPTION_RECORD ExceptionRecord)
    void ExceptionDispatcher::raise(bjit::guest::CallFrame& frame)
    {
        KernelThread& thread = *m_Threads.current();
        const bjit::guest::Address record = frame.GetArgument(0);
        const std::uint32_t callerESP = frame.GetRegister(bjit::guest::Register::ESP);
        const layout::CONTEXT context = contextOf(frame, 1);
        const bjit::guest::Address scratch = reserveScratch(frame);
        const bjit::guest::Address contextAddress = scratch + static_cast<bjit::guest::Address>(offsetof(Scratch, Context));
        bjit::guest::Store(contextAddress, context);

        bjit::guest::Address registration = bjit::guest::Load<bjit::guest::Address>(exceptionListOf(thread));
        while (registration != layout::EndOfExceptionList)
        {
            const auto entry = bjit::guest::Load<layout::ExceptionRegistration>(registration);
            const bjit::guest::Address dispatcherContext = scratch + static_cast<bjit::guest::Address>(offsetof(Scratch, DispatcherContext));
            bjit::guest::Store<bjit::guest::Address>(dispatcherContext, 0);
            const std::array<std::uint32_t, s_StackArguments> arguments = { record, registration, contextAddress, dispatcherContext };
            const bjit::guest::CallResult result = frame.Call(entry.Handler, arguments);
            if (result.Status != bjit::guest::CallStatus::Returned)
            {
                return;
            }
            if (result.EAX == disposition::ContinueExecution)
            {
                frame.GetRegister(bjit::guest::Register::ESP) = callerESP;
                if (bjit::guest::Load<std::uint32_t>(record + static_cast<bjit::guest::Address>(offsetof(layout::EXCEPTION_RECORD, ExceptionFlags))) & s_NonContinuable)
                {
                    fail(frame, record, "A handler continued a noncontinuable exception");
                    return;
                }
                const auto resumed = bjit::guest::Load<layout::CONTEXT>(contextAddress);
                if (resumed.Eip != context.Eip || resumed.Esp != context.Esp)
                {
                    // Resuming elsewhere needs the recompiler to redirect the thread.
                    fail(frame, record, "A handler resumed at another address");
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
        fail(frame, record, "Unhandled exception");
    }

    // VOID RtlUnwind(PVOID TargetFrame, PVOID TargetIp, PEXCEPTION_RECORD ExceptionRecord,
    //     PVOID ReturnValue)
    void ExceptionDispatcher::unwind(bjit::guest::CallFrame& frame)
    {
        KernelThread& thread = *m_Threads.current();
        const bjit::guest::Address target = frame.GetArgument(0);
        bjit::guest::Address record = frame.GetArgument(2);
        const std::uint32_t returnValue = frame.GetArgument(3);
        const std::uint32_t callerESP = frame.GetRegister(bjit::guest::Register::ESP);
        const layout::CONTEXT context = contextOf(frame, 4);
        const bjit::guest::Address scratch = reserveScratch(frame);
        const bjit::guest::Address contextAddress = scratch + static_cast<bjit::guest::Address>(offsetof(Scratch, Context));
        bjit::guest::Store(contextAddress, context);
        if (record == 0)
        {
            record = scratch + static_cast<bjit::guest::Address>(offsetof(Scratch, Record));
            bjit::guest::Store(record, layout::EXCEPTION_RECORD{ .ExceptionCode = s_StatusUnwind, .ExceptionFlags = 0, .ExceptionRecord = 0, .ExceptionAddress = frame.GetReturnAddress(), .NumberParameters = 0, .ExceptionInformation = {} });
        }
        const bjit::guest::Address flags = record + static_cast<bjit::guest::Address>(offsetof(layout::EXCEPTION_RECORD, ExceptionFlags));
        bjit::guest::Store(flags, bjit::guest::Load<std::uint32_t>(flags) | s_Unwinding | (target == 0 ? s_ExitUnwind : 0));

        const bjit::guest::Address list = exceptionListOf(thread);
        bjit::guest::Address registration = bjit::guest::Load<bjit::guest::Address>(list);
        while (registration != layout::EndOfExceptionList && registration != target)
        {
            const auto entry = bjit::guest::Load<layout::ExceptionRegistration>(registration);
            const bjit::guest::Address dispatcherContext = scratch + static_cast<bjit::guest::Address>(offsetof(Scratch, DispatcherContext));
            bjit::guest::Store<bjit::guest::Address>(dispatcherContext, 0);
            const std::array<std::uint32_t, s_StackArguments> arguments = { record, registration, contextAddress, dispatcherContext };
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
                fail(frame, record, "A handler returned an invalid disposition while unwinding");
                return;
            }
            bjit::guest::Store(list, next);
            registration = next;
        }
        frame.GetRegister(bjit::guest::Register::ESP) = callerESP;
        frame.SetResult(returnValue);
    }

    void ExceptionDispatcher::bind(ExportTable& exports)
    {
        exports.bind(ordinal::RtlRaiseException, bjit::guest::CallingConvention::Stdcall, 1, [this](bjit::guest::CallFrame& frame)
        {
            raise(frame);
        });
        exports.bind(ordinal::RtlUnwind, bjit::guest::CallingConvention::Stdcall, 4, [this](bjit::guest::CallFrame& frame)
        {
            unwind(frame);
        });
    }
}
