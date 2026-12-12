#include "dispatch/DispatcherExports.hpp"

#include "Status.hpp"
#include "dispatch/DispatcherLayout.hpp"
#include "objects/ObjectAttributes.hpp"
#include "objects/PoolObject.hpp"

#include <cstddef>

namespace bkrnl
{
    namespace
    {
        namespace ordinal
        {
            constexpr std::uint32_t KeCancelTimer = 97;
            constexpr std::uint32_t KeInitializeDpc = 107;
            constexpr std::uint32_t KeInitializeTimerEx = 113;
            constexpr std::uint32_t KeInsertQueueDpc = 119;
            constexpr std::uint32_t KeRemoveQueueDpc = 137;
            constexpr std::uint32_t KeResetEvent = 138;
            constexpr std::uint32_t KeSetEvent = 145;
            constexpr std::uint32_t KeSetTimer = 149;
            constexpr std::uint32_t KeSetTimerEx = 150;
            constexpr std::uint32_t KeWaitForSingleObject = 159;
            constexpr std::uint32_t NtCreateEvent = 189;
            constexpr std::uint32_t NtCreateSemaphore = 193;
            constexpr std::uint32_t NtReleaseSemaphore = 222;
            constexpr std::uint32_t NtSetEvent = 225;
            constexpr std::uint32_t NtWaitForSingleObject = 233;
            constexpr std::uint32_t NtWaitForSingleObjectEx = 234;
        }

        constexpr std::uint32_t s_ObjectNameExists = 0x40000000;

        bool isTrue(std::uint32_t boolean) noexcept
        {
            return (boolean & 0xFF) != 0;
        }

        // A dispatcher header with an empty waiter list, which points at itself.
        layout::DispatcherHeader headerFor(bjit::guest::Address object, layout::DispatcherType type, std::uint32_t size, std::int32_t signalState)
        {
            const bjit::guest::Address waitList = object + static_cast<bjit::guest::Address>(offsetof(layout::DispatcherHeader, WaitListHead));
            return layout::DispatcherHeader{
                .Type = static_cast<std::uint8_t>(type),
                .Absolute = 0,
                .Size = static_cast<std::uint8_t>(size / 4),
                .Inserted = 0,
                .SignalState = signalState,
                .WaitListHead = { waitList, waitList },
            };
        }

        void storeIfGiven(bjit::guest::Address out, std::uint32_t value)
        {
            if (out != 0)
            {
                bjit::guest::Store(out, value);
            }
        }
    }

    std::optional<bjit::guest::Address> DispatcherExports::waitableObject(std::uint32_t handle) const
    {
        const auto object = m_Objects.reference(handle);
        if (!object)
        {
            return std::nullopt;
        }
        return object->waitObject();
    }

    std::uint32_t DispatcherExports::waitForObject(bjit::guest::CallFrame& frame, bjit::guest::Address object, bool alertable, bjit::guest::Address timeout)
    {
        std::optional<clock::Deadline> deadline;
        if (timeout != 0)
        {
            deadline = clock::deadlineFor(bjit::guest::Load<std::int64_t>(timeout));
        }
        const std::span<const bjit::guest::Address> objects(&object, object != 0 ? 1 : 0);
        if (objects.empty())
        {
            return status::Success;
        }
        return m_Dispatcher.wait(m_Threads.current()->Wait, objects, false, deadline, alertable ? &frame : nullptr);
    }

    void DispatcherExports::waitForHandle(bjit::guest::CallFrame& frame, std::uint32_t handle, bool alertable, bjit::guest::Address timeout)
    {
        const auto object = waitableObject(handle);
        frame.SetResult(object ? waitForObject(frame, *object, alertable, timeout) : status::InvalidHandle);
    }

    template <typename Initialize>
    std::uint32_t DispatcherExports::createObject(ObjectType type, std::uint32_t size, bjit::guest::Address handleOut, bjit::guest::Address attributes, Initialize initialize)
    {
        const auto name = objectName(attributes);
        if (name)
        {
            if (auto existing = m_Objects.findNamed(*name))
            {
                if (existing->type() != type)
                {
                    return status::ObjectTypeMismatch;
                }
                bjit::guest::Store(handleOut, m_Objects.insert(std::move(existing)));
                return s_ObjectNameExists;
            }
        }
        const bjit::guest::Address body = m_Pool.allocate(size);
        if (body == 0)
        {
            return status::InsufficientResources;
        }
        initialize(body);
        auto object = std::make_shared<PoolObject>(type, body, m_Pool);
        if (name)
        {
            m_Objects.insertNamed(*name, object);
        }
        bjit::guest::Store(handleOut, m_Objects.insert(std::move(object)));
        return status::Success;
    }

    void DispatcherExports::bind(ExportTable& exports)
    {
        using bjit::guest::CallFrame;
        using bjit::guest::CallingConvention;
        using layout::DispatcherType;

        // NTSTATUS KeWaitForSingleObject(PVOID Object, KWAIT_REASON WaitReason,
        //     KPROCESSOR_MODE WaitMode, BOOLEAN Alertable, PLARGE_INTEGER Timeout)
        exports.bind(ordinal::KeWaitForSingleObject, CallingConvention::Stdcall, 5, [this](CallFrame& frame)
        {
            frame.SetResult(waitForObject(frame, frame.GetArgument(0), isTrue(frame.GetArgument(3)), frame.GetArgument(4)));
        });
        // NTSTATUS NtWaitForSingleObject(HANDLE Handle, BOOLEAN Alertable, PLARGE_INTEGER Timeout)
        exports.bind(ordinal::NtWaitForSingleObject, CallingConvention::Stdcall, 3, [this](CallFrame& frame)
        {
            waitForHandle(frame, frame.GetArgument(0), isTrue(frame.GetArgument(1)), frame.GetArgument(2));
        });
        // NTSTATUS NtWaitForSingleObjectEx(HANDLE Handle, KPROCESSOR_MODE WaitMode,
        //     BOOLEAN Alertable, PLARGE_INTEGER Timeout)
        exports.bind(ordinal::NtWaitForSingleObjectEx, CallingConvention::Stdcall, 4, [this](CallFrame& frame)
        {
            waitForHandle(frame, frame.GetArgument(0), isTrue(frame.GetArgument(2)), frame.GetArgument(3));
        });

        // LONG KeSetEvent(PRKEVENT Event, KPRIORITY Increment, BOOLEAN Wait)
        exports.bind(ordinal::KeSetEvent, CallingConvention::Stdcall, 3, [this](CallFrame& frame)
        {
            frame.SetResult(static_cast<std::uint32_t>(m_Dispatcher.setEvent(frame.GetArgument(0))));
        });
        // LONG KeResetEvent(PRKEVENT Event)
        exports.bind(ordinal::KeResetEvent, CallingConvention::Stdcall, 1, [this](CallFrame& frame)
        {
            frame.SetResult(static_cast<std::uint32_t>(m_Dispatcher.resetEvent(frame.GetArgument(0))));
        });
        // NTSTATUS NtSetEvent(HANDLE EventHandle, PLONG PreviousState)
        exports.bind(ordinal::NtSetEvent, CallingConvention::Stdcall, 2, [this](CallFrame& frame)
        {
            const auto object = m_Objects.reference(frame.GetArgument(0));
            if (!object || object->type() != ObjectType::Event)
            {
                frame.SetResult(object ? status::ObjectTypeMismatch : status::InvalidHandle);
                return;
            }
            storeIfGiven(frame.GetArgument(1), static_cast<std::uint32_t>(m_Dispatcher.setEvent(object->body())));
            frame.SetResult(status::Success);
        });
        // NTSTATUS NtCreateEvent(PHANDLE EventHandle, POBJECT_ATTRIBUTES ObjectAttributes,
        //     EVENT_TYPE EventType, BOOLEAN InitialState)
        exports.bind(ordinal::NtCreateEvent, CallingConvention::Stdcall, 4, [this](CallFrame& frame)
        {
            const std::uint32_t eventType = frame.GetArgument(2);
            if (eventType > 1)
            {
                frame.SetResult(status::InvalidParameter);
                return;
            }
            const auto type = eventType == 0 ? DispatcherType::NotificationEvent : DispatcherType::SynchronizationEvent;
            const std::int32_t initial = isTrue(frame.GetArgument(3)) ? 1 : 0;
            frame.SetResult(createObject(ObjectType::Event, sizeof(layout::KEVENT), frame.GetArgument(0), frame.GetArgument(1), [&](bjit::guest::Address body)
            {
                bjit::guest::Store(body, layout::KEVENT{ headerFor(body, type, sizeof(layout::KEVENT), initial) });
            }));
        });

        // NTSTATUS NtCreateSemaphore(PHANDLE SemaphoreHandle, POBJECT_ATTRIBUTES
        //     ObjectAttributes, LONG InitialCount, LONG MaximumCount)
        exports.bind(ordinal::NtCreateSemaphore, CallingConvention::Stdcall, 4, [this](CallFrame& frame)
        {
            const auto initial = static_cast<std::int32_t>(frame.GetArgument(2));
            const auto limit = static_cast<std::int32_t>(frame.GetArgument(3));
            if (limit <= 0 || initial < 0 || initial > limit)
            {
                frame.SetResult(status::InvalidParameter);
                return;
            }
            frame.SetResult(createObject(ObjectType::Semaphore, sizeof(layout::KSEMAPHORE), frame.GetArgument(0), frame.GetArgument(1), [&](bjit::guest::Address body)
            {
                bjit::guest::Store(body, layout::KSEMAPHORE{ headerFor(body, DispatcherType::Semaphore, sizeof(layout::KSEMAPHORE), initial), limit });
            }));
        });
        // NTSTATUS NtReleaseSemaphore(HANDLE SemaphoreHandle, LONG ReleaseCount, PLONG PreviousCount)
        exports.bind(ordinal::NtReleaseSemaphore, CallingConvention::Stdcall, 3, [this](CallFrame& frame)
        {
            const auto object = m_Objects.reference(frame.GetArgument(0));
            if (!object || object->type() != ObjectType::Semaphore)
            {
                frame.SetResult(object ? status::ObjectTypeMismatch : status::InvalidHandle);
                return;
            }
            std::int32_t previous = 0;
            const std::uint32_t result = m_Dispatcher.releaseSemaphore(object->body(), static_cast<std::int32_t>(frame.GetArgument(1)), previous);
            if (result == status::Success)
            {
                storeIfGiven(frame.GetArgument(2), static_cast<std::uint32_t>(previous));
            }
            frame.SetResult(result);
        });

        // VOID KeInitializeTimerEx(PKTIMER Timer, TIMER_TYPE Type)
        exports.bind(ordinal::KeInitializeTimerEx, CallingConvention::Stdcall, 2, [](CallFrame& frame)
        {
            const bjit::guest::Address timer = frame.GetArgument(0);
            const auto type = frame.GetArgument(1) == 0 ? DispatcherType::NotificationTimer : DispatcherType::SynchronizationTimer;
            layout::KTIMER fields{};
            fields.Header = headerFor(timer, type, sizeof(layout::KTIMER), 0);
            bjit::guest::Store(timer, fields);
        });
        // BOOLEAN KeSetTimer(PKTIMER Timer, LARGE_INTEGER DueTime, PKDPC Dpc)
        exports.bind(ordinal::KeSetTimer, CallingConvention::Stdcall, 4, [this](CallFrame& frame)
        {
            const auto dueTime = static_cast<std::int64_t>(std::uint64_t(frame.GetArgument(2)) << 32 | frame.GetArgument(1));
            frame.SetResult(m_Timers.set(frame.GetArgument(0), dueTime, 0, frame.GetArgument(3)) ? 1 : 0);
        });
        // BOOLEAN KeSetTimerEx(PKTIMER Timer, LARGE_INTEGER DueTime, LONG Period, PKDPC Dpc)
        exports.bind(ordinal::KeSetTimerEx, CallingConvention::Stdcall, 5, [this](CallFrame& frame)
        {
            const auto dueTime = static_cast<std::int64_t>(std::uint64_t(frame.GetArgument(2)) << 32 | frame.GetArgument(1));
            frame.SetResult(m_Timers.set(frame.GetArgument(0), dueTime, static_cast<std::int32_t>(frame.GetArgument(3)), frame.GetArgument(4)) ? 1 : 0);
        });
        // BOOLEAN KeCancelTimer(PKTIMER Timer)
        exports.bind(ordinal::KeCancelTimer, CallingConvention::Stdcall, 1, [this](CallFrame& frame)
        {
            frame.SetResult(m_Timers.cancel(frame.GetArgument(0)) ? 1 : 0);
        });

        // VOID KeInitializeDpc(PKDPC Dpc, PKDEFERRED_ROUTINE DeferredRoutine, PVOID DeferredContext)
        exports.bind(ordinal::KeInitializeDpc, CallingConvention::Stdcall, 3, [](CallFrame& frame)
        {
            layout::KDPC dpc{};
            dpc.Type = layout::DpcObjectType;
            dpc.DeferredRoutine = frame.GetArgument(1);
            dpc.DeferredContext = frame.GetArgument(2);
            bjit::guest::Store(frame.GetArgument(0), dpc);
        });
        // BOOLEAN KeInsertQueueDpc(PRKDPC Dpc, PVOID SystemArgument1, PVOID SystemArgument2)
        exports.bind(ordinal::KeInsertQueueDpc, CallingConvention::Stdcall, 3, [this](CallFrame& frame)
        {
            frame.SetResult(m_DPCs.insert(frame.GetArgument(0), frame.GetArgument(1), frame.GetArgument(2)) ? 1 : 0);
        });
        // BOOLEAN KeRemoveQueueDpc(PRKDPC Dpc)
        exports.bind(ordinal::KeRemoveQueueDpc, CallingConvention::Stdcall, 1, [this](CallFrame& frame)
        {
            frame.SetResult(m_DPCs.remove(frame.GetArgument(0)) ? 1 : 0);
        });
    }
}
