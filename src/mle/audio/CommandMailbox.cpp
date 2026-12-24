#include "mle/audio/CommandMailbox.h"

namespace mle::audio {
CommandMailbox::CommandMailbox(usize capacity) :
    queue_(capacity) {
}

CommandSubmitResult CommandMailbox::tryPush(const Cmd& cmd) {
    std::scoped_lock lock(producer_mutex_);
    if (!accepting_) {
        return CommandSubmitResult::CLOSED;
    }
    return queue_.push(cmd) ? CommandSubmitResult::ACCEPTED : CommandSubmitResult::FULL;
}

bool CommandMailbox::tryPop(Cmd& cmd) {
    auto next = queue_.pop();
    if (!next) {
        return false;
    }
    cmd = std::move(*next);
    return true;
}

void CommandMailbox::open() {
    std::scoped_lock lock(producer_mutex_);
    accepting_ = true;
}

void CommandMailbox::close() {
    std::scoped_lock lock(producer_mutex_);
    accepting_ = false;
}

void CommandMailbox::reset() {
    std::scoped_lock lock(producer_mutex_);
    while (queue_.pop()) {
    }
    accepting_ = false;
}

bool CommandMailbox::empty() const {
    return queue_.empty();
}
}  // namespace mle::audio
