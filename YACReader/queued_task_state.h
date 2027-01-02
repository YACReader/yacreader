#ifndef QUEUED_TASK_STATE_H
#define QUEUED_TASK_STATE_H

#include <atomic>
#include <optional>
#include <utility>

// Shared between a pool task and the object that queued it. Exactly one side
// wins: the task starts and takes the input, or the owner cancels it and the
// input is released at once, even if the task stays in the queue for longer.
// A task that has already started always runs to the end and delivers its result.
template<typename Input>
class QueuedTaskState
{
public:
    explicit QueuedTaskState(Input input)
        : input(std::move(input))
    {
    }

    std::optional<Input> tryStart()
    {
        if (!queued.exchange(false)) {
            return std::nullopt;
        }
        return std::exchange(input, Input());
    }

    bool tryCancel()
    {
        if (!queued.exchange(false)) {
            return false;
        }
        input = Input();
        return true;
    }

private:
    std::atomic<bool> queued { true };
    Input input; // only for the side that changed queued to false
};

#endif // QUEUED_TASK_STATE_H
