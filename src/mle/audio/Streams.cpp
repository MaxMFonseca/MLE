#include "Streams.h"

#include <iterator>

namespace mle::audio {
StreamHnd Streams::open(Stream::CI ci) {
    auto stream = std::make_unique<Stream>(std::move(ci));
    StreamHnd ret{stream.get()};
    {
        std::scoped_lock lock(mutex_);
        new_streams_.push_back(std::move(stream));
    }
    cv_.notify_one();
    return ret;
}

bool Streams::fill() {
    {
        std::scoped_lock lock(mutex_);
        std::ranges::move(new_streams_, std::back_inserter(streams_));
        new_streams_.clear();
    }
    std::erase_if(streams_, [](const auto& stream) { return stream->closed_.load(std::memory_order_acquire); });

    bool more = false;
    for (const auto& stream : streams_) {
        more = stream->fill(open_) || more;
    }
    return more;
}

void Streams::wait(std::chrono::milliseconds time) {
    std::unique_lock lock(mutex_);
    cv_.wait_for(lock, time, [this] { return !new_streams_.empty(); });
}
}  // namespace mle::audio
