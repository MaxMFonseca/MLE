#include "Profiler.h"

#include <algorithm>
#include <mutex>
#include <unordered_map>

#include "Allocations.h"
#include "Logger.h"
#include "mle/utils/File.h"

namespace mle {
namespace {
// Not part of the service. Ids live in static variables and tracks in threads, and both may be older or younger than the service.
struct ScopeNames {
    std::mutex mutex;
    std::unordered_map<std::string, PerfScopeId> ids;
    std::vector<std::string> names;
};

ScopeNames& scopeNames() {
    static ScopeNames instance;
    return instance;
}

struct Tracks {
    std::mutex mutex;
    std::vector<std::shared_ptr<PerfTrack>> tracks;
};

Tracks& allTracks() {
    static Tracks instance;
    return instance;
}

PerfTrack& currentTrack() {
    thread_local const auto TRACK = PerfTrack::create(threads::currentRole(), threads::currentName());
    return *TRACK;
}

f32 toMs(i64 ns) {
    return as<f32>(as<f64>(ns) / 1e6);
}
}  // namespace

PerfTrack::PerfTrack(ThreadRole role, std::string name) :
    role_(role),
    name_(std::move(name)) {
}

std::shared_ptr<PerfTrack> PerfTrack::create(ThreadRole role, std::string name) {
    auto track = std::make_shared<PerfTrack>(role, std::move(name));
    auto& all = allTracks();
    std::scoped_lock lock(all.mutex);
    all.tracks.push_back(track);
    return track;
}

void PerfTrack::begin(PerfScopeId id, PerfClock::time_point time, u32 allocations) {
    // Room for this one, its end, and the ends of all that are open. Otherwise the tree would get mixed up.
    if (skipped_ > 0 || !events_.fits(open_ + 2)) {
        ++skipped_;
        lost_.fetch_add(1, std::memory_order_relaxed);
        return;
    }
    ++open_;
    (void)events_.push(Event{.ns = time.time_since_epoch().count(), .id = id, .allocations = allocations});
}

void PerfTrack::end(PerfClock::time_point time, u32 allocations) {
    if (skipped_ > 0) {
        --skipped_;
        return;
    }
    --open_;
    (void)events_.push(Event{.ns = time.time_since_epoch().count(), .id = END, .allocations = allocations});
}

Profiler::Scoped::Scoped(PerfScopeId id) {
    if (running()) {
        track_ = &currentTrack();
        track_->begin(id, PerfClock::now(), threadAllocations());
    }
}

Profiler::Scoped::~Scoped() {
    if (track_ != nullptr) {
        track_->end(PerfClock::now(), threadAllocations());
    }
}

PerfScopeId Profiler::scopeId(std::string_view name) {
    auto& sn = scopeNames();
    std::scoped_lock lock(sn.mutex);
    const auto [it, added] = sn.ids.try_emplace(std::string{name}, as<PerfScopeId>(sn.names.size()));
    if (added) {
        sn.names.emplace_back(name);
    }
    return it->second;
}

void Profiler::init(const Path& capture_dir) {
    capture_dir_ = capture_dir;
    capture_cmd_.emplace("perf.capture", "Writes what happens in the next frames to a file for ui.perfetto.dev. How many: 300",
                         [this](const ConArgs& args) { capture(args.get<usize>(0).value_or(300)); });
    print_cmd_.emplace("perf.print", "How long everything takes", [this](const ConArgs&) { MLE_I("Profiler:\n{}", toText()); });

    // What was measured before is not ours.
    auto& all = allTracks();
    std::scoped_lock lock(all.mutex);
    for (auto& track : all.tracks) {
        while (track->events_.pop()) {
        }
        track->run_.clear();
        track->depth_ = 0;
    }
}

void Profiler::shutdown() {
    collect();
    if (capture_runs_ > 0 && !capture_threads_.empty()) {
        finishCapture();
    }
    if (!threads_.empty()) {
        MLE_I("Profiler, last {} runs:\n{}", HISTORY, toText());
    }
}

void Profiler::collect() {
    MLE_ASSERT_THREAD(MAIN);

    std::vector<std::shared_ptr<PerfTrack>> tracks;
    {
        auto& all = allTracks();
        std::scoped_lock lock(all.mutex);
        tracks = all.tracks;
        // Nobody else has it any more: the thread is gone. What it left is read below, for the last time.
        std::erase_if(all.tracks, [](const auto& track) { return track.use_count() == 2; });
    }
    // The main thread comes last: the end of its frame can end a capture, and the others belong in there too.
    std::ranges::partition(tracks, [](const auto& track) { return track->role_ != ThreadRole::MAIN; });

    for (const auto& track : tracks) {
        while (const auto event = track->events_.pop()) {
            const bool is_end = event->id == PerfTrack::END;
            if (is_end && track->depth_ == 0) {
                continue;  // It began before init().
            }
            track->run_.push_back(*event);
            track->depth_ += is_end ? -1 : 1;
            if (track->depth_ == 0) {
                addRun(*track);
                track->run_.clear();
            }
        }
        if (const u64 lost = track->lost_.exchange(0, std::memory_order_relaxed); lost > 0) {
            MLE_W_EVERY(5s, "Profiler: '{}' measures more than fits. {} scopes are missing.", track->name_, lost);
        }
    }
}

Profiler::Node& Profiler::Node::child(PerfScopeId child_id) {
    const auto it = std::ranges::find(children, child_id, [](const auto& c) { return c->id; });
    if (it != children.end()) {
        return **it;
    }
    children.push_back(std::make_unique<Node>());
    children.back()->id = child_id;
    return *children.back();
}

void Profiler::addRun(const PerfTrack& track) {
    // Workers do the same jobs, so it is more useful to see them together.
    auto& root = track.role_ == ThreadRole::WORKER ? threads_["workers"] : threads_[track.name_];

    struct Open {
        Node* node;
        i64 ns;
        u32 allocations;
    };
    std::vector<Open> open{{.node = &root, .ns = 0, .allocations = 0}};
    for (const auto& event : track.run_) {
        if (event.id != PerfTrack::END) {
            open.push_back({.node = &open.back().node->child(event.id), .ns = event.ns, .allocations = event.allocations});
            continue;
        }
        const auto [node, ns, allocations] = open.back();
        open.pop_back();
        node->ns += event.ns - ns;
        node->calls += 1;
        node->allocations += event.allocations - allocations;
    }

    auto& outermost = root.child(track.run_.front().id);
    finishRun(outermost, outermost.runs);
    ++outermost.runs;

    if (capture_runs_ > 0) {
        addToCapture(track);
        if (track.role_ == ThreadRole::MAIN && --capture_runs_ == 0) {
            finishCapture();
        }
    }
}

void Profiler::finishRun(Node& node, u64 run) {
    node.last.at(run % HISTORY) = {.ms = toMs(node.ns), .calls = node.calls, .allocations = node.allocations};
    node.total_ns += as<u64>(node.ns);
    node.ns = 0;
    node.calls = 0;
    node.allocations = 0;
    for (auto& c : node.children) {
        finishRun(*c, run);
    }
}

std::vector<Profiler::ThreadRows> Profiler::rows() const {
    std::vector<ThreadRows> ret;
    for (const auto& [name, root] : threads_) {
        auto& thread = ret.emplace_back(name);
        for (const auto& outermost : root.children) {
            addRows(thread.rows, *outermost, *outermost, 0);
        }
    }
    return ret;
}

void Profiler::addRows(std::vector<Row>& rows, const Node& node, const Node& outermost, usize depth) {
    const auto count = as<usize>(std::min<u64>(outermost.runs, HISTORY));
    auto& row = rows.emplace_back();
    {
        auto& sn = scopeNames();
        std::scoped_lock lock(sn.mutex);
        row.name = sn.names.at(node.id);
    }
    row.depth = depth;
    row.runs = outermost.runs;
    row.total_ms = as<f64>(node.total_ns) / 1e6;

    std::vector<f32> ms;
    for (const auto& run : std::span{node.last}.first(count)) {
        ms.push_back(run.ms);
        row.avg_ms += run.ms / as<f32>(count);
        row.calls += as<f32>(run.calls) / as<f32>(count);
        row.allocations += as<f32>(run.allocations) / as<f32>(count);
    }
    std::ranges::sort(ms);
    row.worst_ms = ms.back();
    row.p99_ms = ms[(count * 99 + 99) / 100 - 1];

    for (const auto& c : node.children) {
        addRows(rows, *c, outermost, depth + 1);
    }
}

std::vector<f32> Profiler::history(std::string_view thread, std::string_view scope) const {
    std::vector<f32> ret;
    const auto it = threads_.find(thread);
    if (it == threads_.end()) {
        return ret;
    }
    const auto id = scopeId(scope);
    for (const auto& node : it->second.children) {
        if (node->id == id) {
            for (u64 run = node->runs - std::min<u64>(node->runs, HISTORY); run < node->runs; ++run) {
                ret.push_back(node->last.at(run % HISTORY).ms);
            }
        }
    }
    return ret;
}

std::string Profiler::toText() const {
    std::string text = fmt::format("{:<40}{:>9}{:>9}{:>9}{:>8}{}\n", "", "avg ms", "p99", "worst", "calls", COUNTS_ALLOCATIONS ? "   allocs" : "");
    for (const auto& thread : rows()) {
        text += thread.name + "\n";
        for (const auto& row : thread.rows) {
            const auto name = std::string((row.depth + 1) * 2, ' ') + row.name;
            text += fmt::format("{:<40}{:>9.3f}{:>9.3f}{:>9.3f}{:>8.1f}", name, row.avg_ms, row.p99_ms, row.worst_ms, row.calls);
            text += COUNTS_ALLOCATIONS ? fmt::format("{:>9.1f}\n", row.allocations) : "\n";
        }
    }
    return text;
}

void Profiler::capture(usize runs) {
    capture_runs_ = runs;
    capture_text_ = "{\"traceEvents\":[\n";
    capture_threads_.clear();
    MLE_I("Profiler: capturing {} frames", runs);
}

void Profiler::addToCapture(const PerfTrack& track) {
    // The Trace Event Format of Chrome, in microseconds.
    if (!std::ranges::contains(capture_threads_, track.id_)) {
        capture_threads_.push_back(track.id_);
        capture_text_ += fmt::format("{{\"ph\":\"M\",\"name\":\"thread_name\",\"pid\":1,\"tid\":{},\"args\":{{\"name\":{:?}}}}},\n", track.id_, track.name_);
    }

    auto& sn = scopeNames();
    std::scoped_lock lock(sn.mutex);
    for (const auto& event : track.run_) {
        const auto us = as<f64>(event.ns) / 1000.0;
        if (event.id == PerfTrack::END) {
            capture_text_ += fmt::format("{{\"ph\":\"E\",\"pid\":1,\"tid\":{},\"ts\":{:.3f}}},\n", track.id_, us);
        } else {
            capture_text_ += fmt::format("{{\"ph\":\"B\",\"name\":{:?},\"pid\":1,\"tid\":{},\"ts\":{:.3f}}},\n", sn.names.at(event.id), track.id_, us);
        }
    }
}

void Profiler::finishCapture() {
    capture_runs_ = 0;
    capture_text_.resize(capture_text_.rfind(','));
    capture_text_ += "\n]}\n";

    std::error_code ec;
    std::filesystem::create_directories(capture_dir_, ec);
    const auto path = capture_dir_ / fmt::format("{}.json", PerfClock::now().time_since_epoch().count());
    if (!isError(writeFileAtomic(path, capture_text_))) {
        MLE_I("Profiler: wrote {}. Open it at https://ui.perfetto.dev", path);
    }
    capture_text_.clear();
    capture_text_.shrink_to_fit();
}
}  // namespace mle
