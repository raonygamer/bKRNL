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
        /// The export ordinals of the functions bound here, by the kernel's names for them.
        namespace ordinal
        {
            constexpr std::uint32_t KeCancelTimer = 97;            ///< KeCancelTimer's export ordinal.
            constexpr std::uint32_t KeInitializeDpc = 107;         ///< KeInitializeDpc's export ordinal.
            constexpr std::uint32_t KeInitializeTimerEx = 113;     ///< KeInitializeTimerEx's export ordinal.
            constexpr std::uint32_t KeInsertQueueDpc = 119;        ///< KeInsertQueueDpc's export ordinal.
            constexpr std::uint32_t KeRemoveQueueDpc = 137;        ///< KeRemoveQueueDpc's export ordinal.
            constexpr std::uint32_t KeResetEvent = 138;            ///< KeResetEvent's export ordinal.
            constexpr std::uint32_t KeSetEvent = 145;              ///< KeSetEvent's export ordinal.
            constexpr std::uint32_t KeSetTimer = 149;              ///< KeSetTimer's export ordinal.
            constexpr std::uint32_t KeSetTimerEx = 150;            ///< KeSetTimerEx's export ordinal.
            constexpr std::uint32_t KeWaitForSingleObject = 159;   ///< KeWaitForSingleObject's export ordinal.
            constexpr std::uint32_t NtCreateEvent = 189;           ///< NtCreateEvent's export ordinal.
            constexpr std::uint32_t NtCreateSemaphore = 193;       ///< NtCreateSemaphore's export ordinal.
            constexpr std::uint32_t NtReleaseSemaphore = 222;      ///< NtReleaseSemaphore's export ordinal.
            constexpr std::uint32_t NtSetEvent = 225;              ///< NtSetEvent's export ordinal.
            constexpr std::uint32_t NtWaitForSingleObject = 233;   ///< NtWaitForSingleObject's export ordinal.
            constexpr std::uint32_t NtWaitForSingleObjectEx = 234; ///< NtWaitForSingleObjectEx's export ordinal.
        }

        /// STATUS_OBJECT_NAME_EXISTS: success, opening an object that already had the name.
        constexpr std::uint32_t ObjectNameExists = 0x40000000;

        /// Reads a BOOLEAN argument, which is only the low byte of its stack slot.
        ///
        /// @param boolean The argument's stack slot.
        /// @return Whether its low byte is nonzero.
        bool IsTrue(std::uint32_t boolean) noexcept
        {
            return (boolean & 0xFF) != 0;
        }

        /// Makes a dispatcher header with an empty waiter list, which points at itself.
        ///
        /// @param object The object's guest address, which the list head points into.
        /// @param type The object's type.
        /// @param size The object's size in bytes.
        /// @param signalState The initial signal state.
        /// @return The header to store at @p object.
        layout::DispatcherHeader HeaderFor(bjit::guest::Address object, layout::DispatcherType type, std::uint32_t size, std::int32_t signalState)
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

        /// Stores an optional out value: does nothing where the title passed no pointer.
        ///
        /// @param out The guest pointer, or 0.
        /// @param value The value.
        void StoreIfGiven(bjit::guest::Address out, std::uint32_t value)
        {
            if (out != 0)
            {
                bjit::guest::Store(out, value);
            }
        }
    }

    std::optional<bjit::guest::Address> DispatcherExports::WaitableObject(std::uint32_t handle) const
    {
        const auto object = objects.Reference(handle);
        if (!object)
        {
            return std::nullopt;
        }
        return object->GetWaitObject();
    }

    std::uint32_t DispatcherExports::WaitForObject(bjit::guest::CallFrame& frame, bjit::guest::Address object, bool alertable, bjit::guest::Address timeout)
    {
        std::optional<clock::Deadline> deadline;
        if (timeout != 0)
        {
            deadline = clock::DeadlineFor(bjit::guest::Load<std::int64_t>(timeout));
        }
        const std::span<const bjit::guest::Address> waitedObjects(&object, object != 0 ? 1 : 0);
        if (waitedObjects.empty())
        {
            return status::Success;
        }
        return dispatcher.Wait(threads.GetCurrent()->Wait, waitedObjects, false, deadline, alertable ? &frame : nullptr);
    }

    void DispatcherExports::WaitForHandle(bjit::guest::CallFrame& frame, std::uint32_t handle, bool alertable, bjit::guest::Address timeout)
    {
        const auto object = WaitableObject(handle);
        frame.SetResult(object ? WaitForObject(frame, *object, alertable, timeout) : status::InvalidHandle);
    }

    template <typename Initialize>
    std::uint32_t DispatcherExports::CreateObject(ObjectType type, std::uint32_t size, bjit::guest::Address handleOut, bjit::guest::Address attributes, Initialize initialize)
    {
        const auto name = ObjectName(attributes);
        if (name)
        {
            if (auto existing = objects.FindNamed(*name))
            {
                if (existing->GetType() != type)
                {
                    return status::ObjectTypeMismatch;
                }
                bjit::guest::Store(handleOut, objects.Insert(std::move(existing)));
                return ObjectNameExists;
            }
        }
        const bjit::guest::Address body = pool.Allocate(size);
        if (body == 0)
        {
            return status::InsufficientResources;
        }
        initialize(body);
        auto object = std::make_shared<PoolObject>(type, body, pool);
        if (name)
        {
            objects.InsertNamed(*name, object);
        }
        bjit::guest::Store(handleOut, objects.Insert(std::move(object)));
        return status::Success;
    }

    void DispatcherExports::Bind(ExportTable& exports)
    {
        using bjit::guest::CallFrame;
        using bjit::guest::CallingConvention;
        using layout::DispatcherType;

        // NTSTATUS KeWaitForSingleObject(PVOID Object, KWAIT_REASON WaitReason,
        //     KPROCESSOR_MODE WaitMode, BOOLEAN Alertable, PLARGE_INTEGER Timeout)
        exports.Bind(ordinal::KeWaitForSingleObject, CallingConvention::Stdcall, 5, [this](CallFrame& frame)
        {
            frame.SetResult(WaitForObject(frame, frame.GetArgument(0), IsTrue(frame.GetArgument(3)), frame.GetArgument(4)));
        });
        // NTSTATUS NtWaitForSingleObject(HANDLE Handle, BOOLEAN Alertable, PLARGE_INTEGER Timeout)
        exports.Bind(ordinal::NtWaitForSingleObject, CallingConvention::Stdcall, 3, [this](CallFrame& frame)
        {
            WaitForHandle(frame, frame.GetArgument(0), IsTrue(frame.GetArgument(1)), frame.GetArgument(2));
        });
        // NTSTATUS NtWaitForSingleObjectEx(HANDLE Handle, KPROCESSOR_MODE WaitMode,
        //     BOOLEAN Alertable, PLARGE_INTEGER Timeout)
        exports.Bind(ordinal::NtWaitForSingleObjectEx, CallingConvention::Stdcall, 4, [this](CallFrame& frame)
        {
            WaitForHandle(frame, frame.GetArgument(0), IsTrue(frame.GetArgument(2)), frame.GetArgument(3));
        });

        // LONG KeSetEvent(PRKEVENT Event, KPRIORITY Increment, BOOLEAN Wait)
        exports.Bind(ordinal::KeSetEvent, CallingConvention::Stdcall, 3, [this](CallFrame& frame)
        {
            frame.SetResult(static_cast<std::uint32_t>(dispatcher.SetEvent(frame.GetArgument(0))));
        });
        // LONG KeResetEvent(PRKEVENT Event)
        exports.Bind(ordinal::KeResetEvent, CallingConvention::Stdcall, 1, [this](CallFrame& frame)
        {
            frame.SetResult(static_cast<std::uint32_t>(dispatcher.ResetEvent(frame.GetArgument(0))));
        });
        // NTSTATUS NtSetEvent(HANDLE EventHandle, PLONG PreviousState)
        exports.Bind(ordinal::NtSetEvent, CallingConvention::Stdcall, 2, [this](CallFrame& frame)
        {
            const auto object = objects.Reference(frame.GetArgument(0));
            if (!object || object->GetType() != ObjectType::Event)
            {
                frame.SetResult(object ? status::ObjectTypeMismatch : status::InvalidHandle);
                return;
            }
            StoreIfGiven(frame.GetArgument(1), static_cast<std::uint32_t>(dispatcher.SetEvent(object->GetBody())));
            frame.SetResult(status::Success);
        });
        // NTSTATUS NtCreateEvent(PHANDLE EventHandle, POBJECT_ATTRIBUTES ObjectAttributes,
        //     EVENT_TYPE EventType, BOOLEAN InitialState)
        exports.Bind(ordinal::NtCreateEvent, CallingConvention::Stdcall, 4, [this](CallFrame& frame)
        {
            const std::uint32_t eventType = frame.GetArgument(2);
            if (eventType > 1)
            {
                frame.SetResult(status::InvalidParameter);
                return;
            }
            const auto type = eventType == 0 ? DispatcherType::NotificationEvent : DispatcherType::SynchronizationEvent;
            const std::int32_t initial = IsTrue(frame.GetArgument(3)) ? 1 : 0;
            frame.SetResult(CreateObject(ObjectType::Event, sizeof(layout::KEVENT), frame.GetArgument(0), frame.GetArgument(1), [&](bjit::guest::Address body)
            {
                bjit::guest::Store(body, layout::KEVENT{ HeaderFor(body, type, sizeof(layout::KEVENT), initial) });
            }));
        });

        // NTSTATUS NtCreateSemaphore(PHANDLE SemaphoreHandle, POBJECT_ATTRIBUTES
        //     ObjectAttributes, LONG InitialCount, LONG MaximumCount)
        exports.Bind(ordinal::NtCreateSemaphore, CallingConvention::Stdcall, 4, [this](CallFrame& frame)
        {
            const auto initial = static_cast<std::int32_t>(frame.GetArgument(2));
            const auto limit = static_cast<std::int32_t>(frame.GetArgument(3));
            if (limit <= 0 || initial < 0 || initial > limit)
            {
                frame.SetResult(status::InvalidParameter);
                return;
            }
            frame.SetResult(CreateObject(ObjectType::Semaphore, sizeof(layout::KSEMAPHORE), frame.GetArgument(0), frame.GetArgument(1), [&](bjit::guest::Address body)
            {
                bjit::guest::Store(body, layout::KSEMAPHORE{ HeaderFor(body, DispatcherType::Semaphore, sizeof(layout::KSEMAPHORE), initial), limit });
            }));
        });
        // NTSTATUS NtReleaseSemaphore(HANDLE SemaphoreHandle, LONG ReleaseCount, PLONG PreviousCount)
        exports.Bind(ordinal::NtReleaseSemaphore, CallingConvention::Stdcall, 3, [this](CallFrame& frame)
        {
            const auto object = objects.Reference(frame.GetArgument(0));
            if (!object || object->GetType() != ObjectType::Semaphore)
            {
                frame.SetResult(object ? status::ObjectTypeMismatch : status::InvalidHandle);
                return;
            }
            std::int32_t previous = 0;
            const std::uint32_t result = dispatcher.ReleaseSemaphore(object->GetBody(), static_cast<std::int32_t>(frame.GetArgument(1)), previous);
            if (result == status::Success)
            {
                StoreIfGiven(frame.GetArgument(2), static_cast<std::uint32_t>(previous));
            }
            frame.SetResult(result);
        });

        // VOID KeInitializeTimerEx(PKTIMER Timer, TIMER_TYPE Type)
        exports.Bind(ordinal::KeInitializeTimerEx, CallingConvention::Stdcall, 2, [](CallFrame& frame)
        {
            const bjit::guest::Address timer = frame.GetArgument(0);
            const auto type = frame.GetArgument(1) == 0 ? DispatcherType::NotificationTimer : DispatcherType::SynchronizationTimer;
            layout::KTIMER fields{};
            fields.Header = HeaderFor(timer, type, sizeof(layout::KTIMER), 0);
            bjit::guest::Store(timer, fields);
        });
        // BOOLEAN KeSetTimer(PKTIMER Timer, LARGE_INTEGER DueTime, PKDPC Dpc)
        exports.Bind(ordinal::KeSetTimer, CallingConvention::Stdcall, 4, [this](CallFrame& frame)
        {
            const auto dueTime = static_cast<std::int64_t>(std::uint64_t(frame.GetArgument(2)) << 32 | frame.GetArgument(1));
            frame.SetResult(timers.Set(frame.GetArgument(0), dueTime, 0, frame.GetArgument(3)) ? 1 : 0);
        });
        // BOOLEAN KeSetTimerEx(PKTIMER Timer, LARGE_INTEGER DueTime, LONG Period, PKDPC Dpc)
        exports.Bind(ordinal::KeSetTimerEx, CallingConvention::Stdcall, 5, [this](CallFrame& frame)
        {
            const auto dueTime = static_cast<std::int64_t>(std::uint64_t(frame.GetArgument(2)) << 32 | frame.GetArgument(1));
            frame.SetResult(timers.Set(frame.GetArgument(0), dueTime, static_cast<std::int32_t>(frame.GetArgument(3)), frame.GetArgument(4)) ? 1 : 0);
        });
        // BOOLEAN KeCancelTimer(PKTIMER Timer)
        exports.Bind(ordinal::KeCancelTimer, CallingConvention::Stdcall, 1, [this](CallFrame& frame)
        {
            frame.SetResult(timers.Cancel(frame.GetArgument(0)) ? 1 : 0);
        });

        // VOID KeInitializeDpc(PKDPC Dpc, PKDEFERRED_ROUTINE DeferredRoutine, PVOID DeferredContext)
        exports.Bind(ordinal::KeInitializeDpc, CallingConvention::Stdcall, 3, [](CallFrame& frame)
        {
            layout::KDPC dpc{};
            dpc.Type = layout::DpcObjectType;
            dpc.DeferredRoutine = frame.GetArgument(1);
            dpc.DeferredContext = frame.GetArgument(2);
            bjit::guest::Store(frame.GetArgument(0), dpc);
        });
        // BOOLEAN KeInsertQueueDpc(PRKDPC Dpc, PVOID SystemArgument1, PVOID SystemArgument2)
        exports.Bind(ordinal::KeInsertQueueDpc, CallingConvention::Stdcall, 3, [this](CallFrame& frame)
        {
            frame.SetResult(dpcs.Insert(frame.GetArgument(0), frame.GetArgument(1), frame.GetArgument(2)) ? 1 : 0);
        });
        // BOOLEAN KeRemoveQueueDpc(PRKDPC Dpc)
        exports.Bind(ordinal::KeRemoveQueueDpc, CallingConvention::Stdcall, 1, [this](CallFrame& frame)
        {
            frame.SetResult(dpcs.Remove(frame.GetArgument(0)) ? 1 : 0);
        });
    }
}
