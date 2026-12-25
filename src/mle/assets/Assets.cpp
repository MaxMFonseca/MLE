#include "Assets.h"

#include <spdlog/fmt/ranges.h>

#include <algorithm>
#include <cstring>
#include <iterator>
#include <ranges>
#include <tuple>
#include <utility>

#include "StandIn.h"
#include "mle/core/FileName.h"
#include "mle/core/Logger.h"
#include "mle/core/Words.h"
#include "mle/gpu/Gpu.h"
#include "mle/lua/Convert.h"
#include "mle/utils/String.h"

namespace mle {
namespace {
constexpr usize MAX_JOBS = 8;                    // More do not make a disk faster.
constexpr u64 MAX_ON_ITS_WAY = u64{256} << 20U;  // The disk can be faster than the way to the card. Then the rest waits there and not in memory.

constexpr u64 PATIENCE = 600;  // Frames, before somebody tries again whether there is memory now. So it does not go back and forth.

/// Not 0 while a thread throws an asset away: what only this one has used is unused for just as long.
thread_local u64 goes_with_ = 0;

std::string fileOf(std::string_view name) {
    return std::string{name.substr(0, name.find('#'))};
}

/// "Spawner.cpp:33"
std::string toText(const std::source_location& place) {
    const std::string_view file = place.file_name();
    return fmt::format("{}:{}", file.substr(file.find_last_of("/\\") + 1), place.line());
}
}  // namespace

namespace assets {
void Slot::removeHandle() {
    // The last one goes with the lock of Assets, because the slot can be gone right after it.
    for (u32 count = handles.load(std::memory_order_relaxed); count > 1;) {
        if (handles.compare_exchange_weak(count, count - 1, std::memory_order_acq_rel)) {
            return;
        }
    }
    if (!is_left_over) {
        Assets::i().removeLastHandle(*this);
    } else if (handles.fetch_sub(1) == 1) {
        delete this;
    }
}

const Asset* standIn(cook::Kind kind) {
    return Assets::i().nothing_.at(std::to_underlying(kind)).get();
}

std::expected<Slot*, std::string> fromLua(cook::Kind kind, const sol::object& v) {
    if (lua::typeOf(v) != sol::type::string) {
        return lua::detail::expectedGot("the name of a file", v);
    }
    const auto name = v.as<std::string>();
    const bool is_lua = kind == cook::Kind::MATERIAL && !MaterialReader::isInModel(name);
    auto mistake = is_lua ? MaterialReader::mistakeIn(name) : Files::i().has(fileOf(name)) ? std::string{} : Files::i().whyMissing(fileOf(name));
    if (const auto front = is_lua || !mistake.empty() ? nullptr : Assets::i().fronts_.get(fileOf(name))) {
        mistake = front->mistakeIn(FileName{name}.part(), kind);
    }
    return mistake.empty() ? std::expected<Slot*, std::string>{Assets::i().request({.kind = kind, .name = name, .user = "data in Lua"})}
                           : std::unexpected(std::move(mistake));
}
}  // namespace assets

Assets::Gone::~Gone() {
    goes_with_ = unused_since;
    slots.clear();
    versions.clear();
    handles.clear();
    goes_with_ = 0;
}

// Start and end

void Assets::init() {
    stand_in_ = assets::makeStandIn();
    const auto& box = standInFor(cook::Kind::MESH);
    box_ = std::make_shared<assets::CardPart>(box);
    box_->send(box, stand_in_->readData(box).value(), pool_, "Stand-in");
    loading_picture_ = assets::makeStandInPicture("Loading", {90, 90, 90, 255}, {110, 110, 110, 255});
    failed_picture_ = assets::makeStandInPicture("Failed", {40, 0, 40, 255}, {255, 0, 255, 255});
    material_buffer_ = unwrap(Gpu::i().create(BufferCI{.name = "Materials", .size = u64{MAX_MATERIALS} * sizeof(MaterialData)}));
    for (const auto kind : {cook::Kind::MATERIAL, cook::Kind::MESH, cook::Kind::CLIP, cook::Kind::TEXTURE}) {
        nothing_.at(std::to_underlying(kind)) = makeVersion(kind, nullptr, {});
    }
    failed_material_ = makeVersion(cook::Kind::MATERIAL, nullptr, {});
    failed_material_->state_ = AssetState::FAILED;
    failed_material_->show();
    plain_material_ = makeVersion(cook::Kind::MATERIAL, nullptr, {});
    plain_material_->state_ = AssetState::READY;
    as<Material&>(*plain_material_).index_ = Material::PLAIN;
    material_data_.assign(Material::FIRST_FREE, as<Material&>(*plain_material_).data());
    // Nothing else can be drawn without them, so they have to be there in the first frame. This takes a few milliseconds.
    std::ignore = Gpu::i().waitUploads();
}

void Assets::shutdown() {
    closing_ = true;
    fronts_.close();
    jobs_.wait();
    // From here on nobody else is there, so nothing needs the lock. First all handles that assets have to each other go.
    arriving_.clear();
    for (const auto& slot : slots_ | std::views::transform([](auto& slots) { return std::views::values(slots); }) | std::views::join) {
        std::ranges::for_each(slot->versions, [](const auto& version) { version->needs_.clear(); });
    }
    std::vector<std::string> left;
    for (auto& slots : slots_) {
        for (auto& [name, slot] : slots) {
            Gone gone;
            std::ranges::for_each(slot->versions, [&](const auto& version) { takeFromCard(*version, gone); });
            if (slot->handles > 0) {
                left.push_back(name);
                slot->is_left_over = true;
                std::ignore = slot.release();  // The last handle takes it along.
            }
        }
        slots.clear();
    }
    if (!left.empty()) {
        MLE_E("Somebody still has these assets at the end: {}", fmt::join(left, ", "));
    }
    on_card_.clear();
}

// Names

std::unique_ptr<Asset> Assets::makeVersion(cook::Kind kind, const assets::FrontHnd& front, std::string_view part_name) const {
    const auto* const part = front ? front->find(part_name, kind) : nullptr;
    const auto& facts = part != nullptr ? front : stand_in_;
    const auto& info = part != nullptr ? *part : standInFor(kind);
    std::unique_ptr<Asset> ret;
    if (kind == cook::Kind::MESH) {
        ret = std::make_unique<Model>(facts, info);
    } else if (kind == cook::Kind::CLIP) {
        ret = std::make_unique<Clip>(facts, info);
    } else if (kind == cook::Kind::MATERIAL) {
        ret = std::make_unique<Material>(facts, info);
    } else {
        ret = std::make_unique<Texture>(facts, info);
    }
    ret->state_ = front && part == nullptr ? AssetState::FAILED : AssetState::LOADING;
    ret->show();
    return ret;
}

const cook::Part& Assets::standInFor(cook::Kind kind) const {
    const auto* const ret = stand_in_->find({}, kind);
    MLE_CHECK(ret != nullptr, "there is no stand-in for this kind of asset");
    return *ret;
}

Geometry Assets::box(const AABB& bounds) const {
    const auto& info = std::get<cook::MeshInfo>(standInFor(cook::Kind::MESH).info);
    const auto offsets = info.offsets();
    const auto& place = box_->place;
    const vec3f size = bounds.size();  // The box is 1 large and stands in the middle of the ground.
    return {
        .indices = place.buffer().vk(),
        .first_index = as<u32>((place.offset + offsets.indices) / sizeof(u16)),
        .positions = place.address(),
        .attributes = place.address() + offsets.attributes,
        .mesh = &info,
        .to_model = {vec4f{size.x, 0.0F, 0.0F, 0.0F}, vec4f{0.0F, size.y, 0.0F, 0.0F}, vec4f{0.0F, 0.0F, size.z, 0.0F},
                     vec4f{bounds.center().x, bounds.center().y, bounds.min().z, 1.0F}},
    };
}

// Handles

Assets::Slot* Assets::request(const Request& wish) {
    auto& slots = slots_.at(std::to_underlying(wish.kind));
    assets::FrontHnd to_check;
    std::unique_lock lock{mutex_};
    auto it = slots.find(wish.name);
    if (it == slots.end()) {
        lock.unlock();
        const FileName file{std::string{wish.name}};
        // A menu may ask for a thousand icons in one frame, and nothing depends on their size.
        const bool needs_facts = wish.kind == cook::Kind::MESH || wish.kind == cook::Kind::CLIP;
        const auto front = needs_facts ? fronts_.get(fileOf(wish.name)) : wish.kind == cook::Kind::TEXTURE ? fronts_.known(file.file()) : nullptr;
        auto version = makeVersion(wish.kind, front, file.part());
        lock.lock();
        bool is_new = false;
        std::tie(it, is_new) = slots.try_emplace(file.text);
        if (is_new) {  // Otherwise another thread was faster.
            auto& slot = *(it->second = std::make_unique<Slot>());
            slot.name = file.text;
            slot.kind = wish.kind;
            slot.first_user = wish.user.empty() ? toText(wish.place) : std::string{wish.user};
            slot.shown[Slot::MAIN] = slot.shown[Slot::RENDER] = version.get();
            const bool is_loading = version->state() == AssetState::LOADING;
            if (is_loading || fronts_.known(file.file()) != front) {  // Or the file has changed since then.
                loadLater(slot);
            } else if (front->error.empty()) {
                MLE_E("{}", front->mistakeIn(file.part(), wish.kind));
                to_check = front;
            }
            slot.versions.push_back(std::move(version));
        }
    }
    auto& slot = *it->second;
    slot.addHandle();
    unused_.erase({std::exchange(slot.unused_since, 0), &slot});
    const bool goes_first = (wish.is_urgent || wish.is_needed) && std::erase(queue_, &slot) > 0;
    if (goes_first) {
        queue_.push_front(&slot);
    }
    const bool is_urgent = goes_first && wish.is_urgent;
    loading_ += is_urgent ? 1 : 0;
    lock.unlock();

    if (to_check) {
        jobs_.run(JobPrio::BACKGROUND, [this, to_check] { fronts_.check(to_check); });  // Maybe its source has it already.
    }
    if (is_urgent) {
        jobs_.run(JobPrio::NORMAL, [this] { loadNext(); });
    } else {
        startLoading();
    }
    return &slot;
}

void Assets::removeLastHandle(Slot& slot) {
    const std::scoped_lock lock{mutex_};
    if (slot.handles.fetch_sub(1, std::memory_order_acq_rel) == 1 && !slot.is_loading) {
        addToUnused(slot);
    }
}

void Assets::addToUnused(Slot& slot) {
    // What has failed needs no memory. It stays, so that nobody hears of it twice.
    if (slot.get()->state() == AssetState::READY) {
        slot.unused_since = goes_with_ != 0 ? goes_with_ : ++last_unused_;
        unused_.emplace(slot.unused_since, &slot);
    }
}

void Assets::replaceMaterial(const std::string& name, const std::string& by) {
    Gone gone;
    {
        const std::scoped_lock lock{mutex_};
        replaced_[name] = by;
        const auto& slots = slots_.at(std::to_underlying(cook::Kind::MATERIAL));
        if (const auto it = slots.find(name); it != slots.end()) {
            loadAgain(*it->second, gone);
        }
    }
    startLoading();
}

// Loading

void Assets::startLoading() {
    while (true) {
        {
            const std::scoped_lock lock{mutex_};
            if (closing_ || queue_.empty() || loading_ >= MAX_JOBS || on_its_way_ >= MAX_ON_ITS_WAY) {
                return;
            }
            ++loading_;
        }
        jobs_.run(JobPrio::BACKGROUND, [this] { loadNext(); });
    }
}

void Assets::loadLater(Slot& slot) {
    slot.is_loading = true;
    unused_.erase({std::exchange(slot.unused_since, 0), &slot});  // Nobody may remove it before its turn.
    queue_.push_back(&slot);
}

/// Only one, so that other jobs get their turn.
void Assets::loadNext() {
    Slot* slot = nullptr;
    Gone gone;
    {
        const std::scoped_lock lock{mutex_};
        if (!closing_ && !queue_.empty()) {
            slot = queue_.front();
            queue_.pop_front();
            slot->is_stale = false;
            slot->lacks = 0;
            if (slot->handles == 0) {  // Nobody waits for it any more.
                remove(*std::exchange(slot, nullptr), gone);
            }
        }
    }
    std::string to_cook;
    auto arriving = slot == nullptr ? std::nullopt : slot->kind == cook::Kind::MATERIAL ? loadMaterial(*slot, to_cook) : load(*slot, to_cook);
    {
        const std::scoped_lock lock{mutex_};
        if (arriving) {
            arriving_.push_back(std::move(*arriving));
        }
        --loading_;
    }
    if (!to_cook.empty()) {
        fronts_.whenCooked(to_cook, [this, slot] {
            {
                const std::scoped_lock lock{mutex_};
                queue_.push_front(slot);
            }
            startLoading();
        });
    }
    startLoading();
}

std::optional<Assets::Arriving> Assets::load(Slot& slot, std::string& to_cook) {
    const FileName name{slot.name};
    const auto front = fronts_.get(fileOf(slot.name));
    if (!front) {
        to_cook = name.file();
        return std::nullopt;
    }
    Arriving ret{.slot = &slot, .version = makeVersion(slot.kind, front, name.part())};
    if (ret.version->state() == AssetState::FAILED) {
        ret.is_gone = front->error.empty();
        ret.error = ret.is_gone ? front->mistakeIn(name.part(), slot.kind) : "";  // The other one has been reported.
        fronts_.check(front);
        return ret;
    }
    ret.error = send(ret);
    if (!ret.error.empty() && !std::exchange(slot.has_failed_once, true)) {
        // Maybe somebody has written the file again since its facts were read.
        fronts_.forget(front);
        {
            Gone gone;
            const std::scoped_lock lock{mutex_};
            on_its_way_ -= ret.bytes;
            takeFromCard(*ret.version, gone);
        }
        return load(slot, to_cook);
    }
    slot.has_failed_once = false;
    // Without memory for it on the card nobody needs its materials. They would come and go with every try.
    const bool has_room = !std::ranges::contains(ret.version->on_card_, assets::CardPart::State::NO_ROOM, &assets::CardPart::state);
    if (slot.kind == cook::Kind::MESH && ret.error.empty() && has_room) {
        auto& model = as<Model&>(*ret.version);
        model.materials_ = model.materialNumbers();
        for (const u32 number : model.materials_) {
            const auto material = fmt::format("{}#{}", front->name, front->file.parts()[number].name);
            model.needs_.push_back(AssetHnd<Asset>{request({.kind = cook::Kind::MATERIAL, .name = material, .is_needed = true, .user = slot.name})});
        }
    }
    fronts_.check(front);
    return ret;
}

std::optional<Assets::Arriving> Assets::loadMaterial(Slot& slot, std::string& to_cook) {
    std::string name;
    {
        const std::scoped_lock lock{mutex_};
        const auto it = replaced_.find(slot.name);
        name = it != replaced_.end() && !it->second.empty() ? it->second : slot.name;
    }
    auto found = material_reader_.read(name);
    {
        const std::scoped_lock lock{mutex_};
        slot.files = std::move(found.files);
    }
    if (!found.to_cook.empty()) {
        to_cook = std::move(found.to_cook);
        return std::nullopt;
    }
    Arriving ret{.slot = &slot, .version = makeVersion(slot.kind, nullptr, {}), .error = std::move(found.error), .is_gone = found.is_gone};
    if (!found.look) {
        ret.version->state_ = AssetState::FAILED;
        return ret;
    }
    auto& material = as<Material&>(*ret.version);
    material.look_ = std::move(found.look);
    MaterialData numbers{};
    Material::forEachPicture(*material.look_, numbers, [&](const std::string& picture, u32& /*number*/) {
        material.needs_.push_back(AssetHnd<Asset>{request({.kind = cook::Kind::TEXTURE, .name = picture, .is_needed = true, .user = slot.name})});
    });
    return ret;
}

std::string Assets::send(Arriving& to) {
    for (const auto* const part : {to.version->part_, to.version->alsoNeeds()}) {
        if (part == nullptr) {
            continue;
        }
        {
            const std::scoped_lock lock{mutex_};
            if (on_card_.contains(keyOf(*part))) {
                std::ignore = addPart(to, *part);
                continue;
            }
        }
        auto data_r = part->size > 0 ? to.version->front_->readData(*part) : std::unexpected(fmt::format("{} is empty", to.slot->name));
        if (!data_r) {
            return std::move(data_r).error();
        }
        assets::CardPart* sender = nullptr;
        {
            const std::scoped_lock lock{mutex_};
            sender = addPart(to, *part);
        }
        if (sender != nullptr) {
            makeRoom();
            sender->send(*part, std::move(*data_r), pool_, to.slot->name);
        }
    }
    return {};
}

std::pair<u64, u32> Assets::keyOf(const cook::Part& part) const {
    const auto it = skipped_.find(part.hash);
    return {part.hash, it != skipped_.end() ? it->second : 0};
}

assets::CardPart* Assets::addPart(Arriving& to, const cook::Part& part) {
    const auto key = keyOf(part);
    const auto [it, is_new] = on_card_.try_emplace(key);
    if (is_new) {
        it->second = std::make_shared<assets::CardPart>(part, key.second);
        used_ += it->second->bytes;
        on_its_way_ += it->second->bytes;
        to.bytes += it->second->bytes;
    }
    to.version->on_card_.push_back(it->second);
    return is_new ? it->second.get() : nullptr;
}

// Changed files

void Assets::reload(const std::vector<std::string>& files) {
    MLE_ASSERT_THREAD(MAIN);
    fronts_.reload(files);
    jobs_.run(JobPrio::NORMAL, [this, files] {
        // This also returns files that only use one of the others. What a model says is new in loadAgain(), when somebody has cooked it.
        auto changed = material_reader_.reload(files);
        std::ranges::copy_if(files, std::back_inserter(changed), [](const std::string& file) { return file.ends_with(Words::LUA); });
        for (const auto& file : changed) {
            loadAgain(file);
        }
    });
}

void Assets::loadAgain(const std::string& file) {
    Gone gone;
    {
        const std::scoped_lock lock{mutex_};
        std::vector<Slot*> found;
        for (const auto kind : {cook::Kind::MESH, cook::Kind::CLIP, cook::Kind::TEXTURE}) {
            const auto& slots = slots_.at(std::to_underlying(kind));
            for (auto it = slots.lower_bound(file); it != slots.end() && it->first.starts_with(file); ++it) {
                if (fileOf(it->first) == file) {
                    found.push_back(it->second.get());
                }
            }
        }
        for (const auto& slot : slots_.at(std::to_underlying(cook::Kind::MATERIAL)) | std::views::values) {
            if (slot->is_loading || std::ranges::contains(slot->files, file)) {  // Until it is loaded, nobody knows its files.
                found.push_back(slot.get());
            }
        }
        std::ranges::for_each(found, [&](Slot* slot) { loadAgain(*slot, gone); });
    }
    startLoading();
}

void Assets::loadAgain(Slot& slot, Gone& gone) {
    const auto is_same = [&] {
        const auto front = fronts_.known(fileOf(slot.name));
        const auto& shown = *slot.shown[Slot::RENDER].load(std::memory_order_relaxed);
        return slot.kind != cook::Kind::MATERIAL && shown.state() == AssetState::READY && front && shown.front_->isLike(*front);
    };
    if (slot.is_loading) {
        slot.is_stale = true;
    } else if (slot.handles == 0) {
        remove(slot, gone);
    } else if (!is_same()) {
        loadLater(slot);
    }
}

// Frames

void Assets::beginDrawing() {
    MLE_ASSERT_THREAD(RENDER);
    frame_.fetch_add(1, std::memory_order_relaxed);
    {
        Gone gone;
        const std::scoped_lock lock{mutex_};
        // A model is only shown with its materials, and these with their pictures. So look again when something has changed.
        for (bool is_new = true; is_new;) {
            const auto arrived = std::ranges::partition(arriving_, [this](Arriving& arriving) { return !hasArrived(arriving); });
            is_new = !arrived.empty();
            std::vector<Arriving> now{std::make_move_iterator(arrived.begin()), std::make_move_iterator(arrived.end())};
            arriving_.erase(arrived.begin(), arrived.end());
            std::ranges::for_each(now, [&](Arriving& arriving) { show(arriving, gone); });
        }
        if (std::exchange(materials_changed_, false)) {
            writeMaterials();
        }
    }
    pool_.trim();
    startLoading();
}

bool Assets::hasArrived(Arriving& arriving) {
    if (std::ranges::contains(arriving.version->on_card_, assets::CardPart::State::ON_ITS_WAY, &assets::CardPart::state)) {
        return false;
    }
    on_its_way_ -= std::exchange(arriving.bytes, 0);
    return !std::ranges::contains(arriving.version->needs_, AssetState::LOADING, &AssetHnd<Asset>::state);
}

void Assets::show(Arriving& arriving, Gone& gone) {
    auto& version = *arriving.version;
    auto& slot = *arriving.slot;
    const auto has = [&](assets::CardPart::State state) { return std::ranges::contains(version.on_card_, state, &assets::CardPart::state); };
    const auto& before = *slot.shown[Slot::RENDER].load(std::memory_order_relaxed);
    if (has(assets::CardPart::State::NO_ROOM)) {
        const u64 hash = version.on_card_.front()->hash;
        const u32 skipped = version.on_card_.front()->skipped;
        u64 bytes = 0;
        std::ranges::for_each(version.on_card_, [&](const auto& part) { bytes += part->bytes; });
        takeFromCard(version, gone);
        gone.versions.push_back(std::move(arriving.version));
        if (!before.on_card_.empty() && before.on_card_.front()->hash == hash && before.on_card_.front()->skipped > skipped) {
            skipped_[hash] = before.on_card_.front()->skipped;  // It only wanted to be larger, so it stays as it is.
            last_smaller_ = frame_.load(std::memory_order_relaxed);
            loadLater(slot);
        } else {
            slot.lacks = bytes;
            no_room_.push_back(&slot);  // relieveCard() goes on with it.
        }
        return;
    }
    if (has(assets::CardPart::State::FAILED)) {
        arriving.error = fmt::format("{}: the graphics card cannot take this", slot.name);
    }
    if (version.state_ != AssetState::FAILED && slot.kind == cook::Kind::MATERIAL && !takeRow(slot)) {
        arriving.error = fmt::format("{}: there cannot be more than {} materials", slot.name, MAX_MATERIALS - Material::FIRST_FREE);
    }
    if (!arriving.error.empty()) {
        MLE_E("{}", arriving.error);
        version.state_ = AssetState::FAILED;
    }
    for_main_.push_back(&slot);
    if (version.state_ == AssetState::FAILED) {
        takeFromCard(version, gone);
        if (!arriving.is_gone && before.state_ == AssetState::READY && (slot.kind == cook::Kind::MATERIAL || !before.on_card_.empty())) {
            gone.versions.push_back(std::move(arriving.version));  // The last good one stays.
            return;
        }
    } else {
        // A picture without data only makes room for itself, see replaceByStandIn().
        const bool is_there = slot.kind == cook::Kind::MATERIAL || !version.on_card_.empty();
        version.state_ = is_there ? AssetState::READY : AssetState::LOADING;
        version.last_drawn_ = before.state_ == AssetState::READY ? before.last_drawn_.load() : frame_.load();  // Whoever asks for something wants to draw it.
        version.show();
    }
    if (slot.kind == cook::Kind::MATERIAL && version.state_ == AssetState::READY) {
        auto& material = as<Material&>(version);
        material.index_ = slot.row;
        std::ranges::for_each(material.mistakesInPictures(), [&](const auto& mistake) { MLE_W("{}: {}", slot.name, mistake); });
    }
    slot.shown[Slot::RENDER].store(&version, std::memory_order_release);
    slot.versions.push_back(std::move(arriving.version));
    materials_changed_ = materials_changed_ || slot.kind == cook::Kind::MATERIAL || slot.kind == cook::Kind::TEXTURE;
}

bool Assets::takeRow(Slot& slot) {
    if (slot.row == 0 && !free_rows_.empty()) {
        slot.row = free_rows_.back();
        free_rows_.pop_back();
    } else if (slot.row == 0 && material_data_.size() < MAX_MATERIALS) {
        slot.row = as<u32>(material_data_.size());
        material_data_.emplace_back();
    }
    return slot.row != 0;
}

/// All of them, because a picture with a new number may be in any. That only happens when something is loaded, and 1,000 materials are 128 KB.
void Assets::writeMaterials() {
    // These are drawn with a picture that says what they are.
    material_data_[Material::LOADING].base_color_tex = loading_picture_->tex();
    material_data_[Material::FAILED].base_color_tex = failed_picture_->tex();
    for (const auto& slot : slots_.at(std::to_underlying(cook::Kind::MATERIAL)) | std::views::values) {
        if (const auto* const shown = slot->shown[Slot::RENDER].load(std::memory_order_relaxed); shown->state() == AssetState::READY) {
            material_data_[slot->row] = as<const Material&>(*shown).data();
        }
    }
    auto& frame = Gpu::i().frame();
    const u64 size = material_data_.size() * sizeof(MaterialData);
    const auto from = frame.alloc<MaterialData>(material_data_.size());
    std::memcpy(from.cpu, material_data_.data(), as<usize>(size));
    // The frames before this one still read the old numbers. So the copy waits for them, and everything after it waits for the copy.
    using Stage = vk::PipelineStageFlagBits2;
    using Access = vk::AccessFlagBits2;
    const auto wait = [cmd = frame.cmd()](Stage before, Access written, Stage after, Access access) {
        const vk::MemoryBarrier2 barrier{.srcStageMask = before, .srcAccessMask = written, .dstStageMask = after, .dstAccessMask = access};
        cmd.pipelineBarrier2({.memoryBarrierCount = 1, .pMemoryBarriers = &barrier});
    };
    wait(Stage::eAllCommands, Access::eTransferWrite, Stage::eCopy, Access::eTransferWrite);
    const vk::BufferCopy region{.srcOffset = from.offset, .dstOffset = 0, .size = size};
    frame.cmd().copyBuffer(from.buffer, material_buffer_->vk(), 1, &region);
    wait(Stage::eCopy, Access::eTransferWrite, Stage::eAllCommands, Access::eShaderStorageRead);
}

void Assets::beginFrame() {
    MLE_ASSERT_THREAD(MAIN);
    {
        Gone gone;
        const std::scoped_lock lock{mutex_};
        for (auto* const slot : for_main_) {
            const auto* const newest = slot->shown[Slot::RENDER].load(std::memory_order_relaxed);
            slot->shown[Slot::MAIN].store(newest, std::memory_order_release);
            // Now nobody draws the older ones any more, only the card itself in the frames before this one.
            for (auto& version : slot->versions) {
                if (version.get() != newest) {
                    takeFromCard(*version, gone);
                }
            }
            slot->is_loading = false;
            if (slot->is_stale) {
                loadLater(*slot);
            } else if (slot->handles == 0) {
                addToUnused(*slot);
            }
        }
        for_main_.clear();
    }
    makeRoom();
    relieveCard();
}

// Memory

void Assets::takeFromCard(Asset& version, Gone& gone) {
    std::ranges::move(version.needs_, std::back_inserter(gone.handles));
    version.needs_.clear();
    for (auto& part : std::exchange(version.on_card_, {})) {
        const auto it = on_card_.find({part->hash, part->skipped});
        part.reset();
        if (it->second.use_count() == 1) {
            used_ -= it->second->bytes;
            on_card_.erase(it);
        }
    }
    version.show();
}

void Assets::remove(Slot& slot, Gone& gone) {
    std::ranges::for_each(slot.versions, [&](const auto& version) { takeFromCard(*version, gone); });
    unused_.erase({slot.unused_since, &slot});
    if (slot.row != 0) {
        free_rows_.push_back(slot.row);  // The next one is only written there in a later frame.
    }
    auto& slots = slots_.at(std::to_underlying(slot.kind));
    const auto it = slots.find(slot.name);
    gone.slots.push_back(std::move(it->second));
    slots.erase(it);
}

void Assets::makeRoom() {
    dropUnused(limit());
    const std::scoped_lock lock{mutex_};
    if (used_ > limit() && !std::exchange(has_warned_, true)) {
        MLE_W("The models and pictures in use need {}, more than the {} of assets.memory_mb", bytesToString(used_), bytesToString(limit()));
    }
}

bool Assets::dropUnused(u64 limit) {
    u64 dropped = 0;
    while (true) {
        Gone gone;  // Each round, because the materials and pictures of a model are only unused when it has really gone.
        const std::scoped_lock lock{mutex_};
        if (used_ <= limit || unused_.empty()) {
            return dropped > 0;
        }
        const auto oldest = *unused_.begin();
        gone.unused_since = oldest.first;
        const u64 before = used_;
        remove(*oldest.second, gone);
        dropped += before - used_;
    }
}

u64 Assets::cardMemory(u64 real) const {
    const u64 setting = card_setting_.get();
    return setting > 0 ? std::min(setting << 20U, real) : real;
}

u64 Assets::limit() const {
    const u64 setting = memory_setting_.get();
    return setting > 0 ? setting << 20U : cardMemory(Gpu::i().card().videoMemory()) / 2;
}

Assets::Memory Assets::memory() const {
    const std::scoped_lock lock{mutex_};
    return {.used = used_, .limit = limit()};
}

void Assets::relieveCard() {
    constexpr u64 PAUSE = 10;  // Frames, until what somebody has thrown away is really gone
    std::unique_lock lock{mutex_};
    const u64 now = frame_.load(std::memory_order_relaxed);
    const auto is_changing = [this](const auto& slot) {
        return slot->is_loading && slot->versions.back()->part_->hash == *changing_ && !std::ranges::contains(no_room_, slot.get());
    };
    if (now < next_look_ || (changing_ && std::ranges::any_of(slots_.at(std::to_underlying(cook::Kind::TEXTURE)) | std::views::values, is_changing))) {
        return;
    }
    next_look_ = now + PAUSE;
    changing_.reset();
    if (std::exchange(has_made_room_, false)) {
        std::ranges::for_each(std::exchange(no_room_, {}), [this](Slot* slot) { loadLater(*slot); });
        return;
    }
    const auto memory = Gpu::i().memory();
    // When nothing is left at all, everything new is put into the slow memory of the computer, and nobody says so. So this is a bit earlier.
    const u64 available = cardMemory(memory.available) / 100 * 95;
    const u64 used = memory.on_card - std::min(memory.reserve, memory.on_card);
    if (no_room_.empty() && used <= available) {
        const u64 comfortable = available / 10 * 8;
        if (next_try_ != 0 && now >= next_try_ && used < comfortable) {
            next_try_ = loadWhatFits(comfortable - used) ? now + PATIENCE : 0;
            return;
        }
        if (!skipped_.empty() && now > last_smaller_ + PATIENCE && used < comfortable) {
            std::ignore = changeOnePicture(false, comfortable - used);
        }
        return;
    }
    lock.unlock();
    const bool has_dropped = dropUnused(0);
    lock.lock();
    has_made_room_ = has_dropped;
    if (!has_made_room_ && changeOnePicture(true, 0)) {
        has_made_room_ = true;
        if (std::exchange(last_smaller_, now) == 0) {
            MLE_W("The memory of the graphics card is full, so some pictures get smaller. {} are in use, and there are {}", bytesToString(used),
                  bytesToString(available));
        }
    }
    if (has_made_room_ || on_its_way_ > 0) {
        return;  // What still arrives can get smaller then.
    }
    // There is not even memory for a smaller picture, so the large one has to go first. In a few frames there is room for the others too.
    const auto large = std::ranges::partition(no_room_, [this](const Slot* slot) { return !canComeBack(*slot); });
    has_made_room_ = !large.empty();
    std::ranges::for_each(large, [this](Slot* slot) { replaceByStandIn(*slot); });
    no_room_.erase(large.begin(), large.end());
    if (has_made_room_) {
        return;
    }
    for (auto* const slot : std::exchange(no_room_, {})) {
        next_try_ = now + PATIENCE;
        arriving_.push_back({
            .slot = slot,
            .version = makeVersion(slot->kind, fronts_.known(fileOf(slot->name)), FileName{slot->name}.part()),
            .error = fmt::format("{} does not fit into the memory of the graphics card", slot->name),
        });
    }
}

bool Assets::loadWhatFits(u64 free) {
    bool is_some_left = false;
    for (const auto& slot : slots_ | std::views::join | std::views::values) {
        if (slot->lacks == 0 || slot->is_loading) {
            continue;
        }
        if (slot->handles > 0 && slot->lacks < free) {
            free -= slot->lacks;
            loadLater(*slot);
        } else {
            is_some_left = true;
        }
    }
    return is_some_left;
}

bool Assets::changeOnePicture(bool smaller, u64 free) {
    constexpr u32 MIN_SIZE = 64;   // Below that there is nothing to win.
    constexpr u64 ON_SCREEN = 60;  // Frames since somebody has drawn it
    struct Picture {
        const cook::TextureInfo* info = nullptr;
        u32 skipped = 0;
        u64 bytes = 0;
        u64 drawn = 0;
        std::vector<Slot*> slots{};
    };
    std::map<u64, Picture> pictures;  // By their hash
    const auto add_use = [&](const Asset& version, u64 drawn) {
        if (const auto it = version.on_card_.empty() ? pictures.end() : pictures.find(version.on_card_.front()->hash); it != pictures.end()) {
            it->second.drawn = std::max(it->second.drawn, drawn);
        }
    };
    const auto shown = [](const Slot& slot) -> const Asset& { return *slot.shown[Slot::RENDER].load(std::memory_order_relaxed); };
    for (const auto& slot : slots_.at(std::to_underlying(cook::Kind::TEXTURE)) | std::views::values) {
        const auto& version = shown(*slot);
        if (version.on_card_.empty()) {
            continue;
        }
        const auto& part = *version.on_card_.front();
        auto& picture = pictures[part.hash];
        picture.info = &as<const Texture&>(version).info();
        picture.skipped = part.skipped;
        picture.bytes = part.bytes;
        picture.slots.push_back(slot.get());
        add_use(version, version.last_drawn_);
    }
    for (const auto& slot : slots_.at(std::to_underlying(cook::Kind::MATERIAL)) | std::views::values) {
        std::ranges::for_each(shown(*slot).needs_, [&](const auto& picture) { add_use(shown(*picture.slot_), shown(*slot).last_drawn_); });
    }

    const u64 now = frame_.load(std::memory_order_relaxed);
    const std::pair<const u64, Picture>* best = nullptr;
    const auto rank = [&](const Picture& picture) {
        // First one step for each that is not on the screen, and only then the next one, so nothing comes back as a few pixels.
        const u64 on_screen = picture.drawn + ON_SCREEN > now ? 1 : 0;
        return smaller ? std::array{on_screen, u64{picture.skipped}, on_screen != 0 ? 0 : picture.drawn, max<u64>() - picture.bytes}
                       : std::array{max<u64>() - picture.drawn, picture.bytes, u64{0}, u64{0}};
    };
    for (const auto& entry : pictures) {
        const auto& picture = entry.second;
        const vec2u size = picture.info->size(picture.skipped + 1);
        const bool is_possible =
            smaller ? picture.skipped + 1 < picture.info->mips && std::max(size.x, size.y) >= MIN_SIZE : picture.skipped > 0 && picture.bytes * 4 < free;
        const auto can_change = [this](const Slot* slot) { return !slot->is_loading && canComeBack(*slot); };
        if (is_possible && (best == nullptr || rank(picture) < rank(best->second)) && std::ranges::all_of(picture.slots, can_change)) {
            best = &entry;
        }
    }
    if (best == nullptr) {
        if (!smaller) {  // Those that nobody has loaded any more can come back large.
            std::erase_if(skipped_, [&](const auto& entry) { return !pictures.contains(entry.first); });
        }
        return false;
    }
    const auto& [hash, picture] = *best;
    skipped_[hash] = picture.skipped + (smaller ? 1 : -1);
    std::erase_if(skipped_, [](const auto& entry) { return entry.second == 0; });
    changing_ = hash;
    for (auto* const slot : picture.slots) {
        if (no_room_.empty()) {
            loadLater(*slot);
        } else {
            replaceByStandIn(*slot);
        }
    }
    return true;
}

bool Assets::canComeBack(const Slot& slot) const {
    const auto front = fronts_.known(fileOf(slot.name));
    const auto* const part = front ? front->find(FileName{slot.name}.part(), slot.kind) : nullptr;
    const auto& shown = *slot.shown[Slot::RENDER].load(std::memory_order_relaxed);
    return part != nullptr && slot.kind == cook::Kind::TEXTURE && !shown.on_card_.empty() && shown.on_card_.front()->hash == part->hash;
}

void Assets::replaceByStandIn(Slot& slot) {
    slot.is_loading = true;
    slot.is_stale = true;
    unused_.erase({std::exchange(slot.unused_since, 0), &slot});
    arriving_.push_back({.slot = &slot, .version = makeVersion(slot.kind, fronts_.known(fileOf(slot.name)), FileName{slot.name}.part())});
}

void Assets::print(std::string_view text) const {
    std::vector<std::pair<u64, std::string>> lines;
    u64 bytes = 0;
    {
        const std::scoped_lock lock{mutex_};
        for (const auto& slot : slots_ | std::views::transform([](const auto& slots) { return std::views::values(slots); }) | std::views::join) {
            if (!slot->name.contains(text)) {
                continue;
            }
            u64 size = 0;
            std::ranges::for_each(slot->versions,
                                  [&](const auto& version) { std::ranges::for_each(version->on_card_, [&](const auto& part) { size += part->bytes; }); });
            lines.emplace_back(size, fmt::format("{}: {}, {}, {}, handles: {}, first asked for by {}", slot->name, toLower(enumName(slot->kind)),
                                                 toLower(enumName(slot->get()->state())), bytesToString(size), slot->handles.load(), slot->first_user));
        }
        bytes = used_;
    }
    std::ranges::sort(lines, std::ranges::greater{});
    for (const auto& line : lines | std::views::values) {
        MLE_I("{}", line);
    }
    MLE_I("{} assets. All together use {} of the graphics card", lines.size(), bytesToString(bytes));
}

// Groups

AssetGroup Assets::startGroup(std::span<const std::string> names, bool load) {
    AssetGroup ret;
    ret.state_ = std::make_shared<AssetGroup::State>();
    std::ranges::transform(names, std::back_inserter(ret.state_->entries), [](const auto& name) { return AssetGroup::Entry{.name = name}; });
    for (usize i = 0; i < std::min(names.size(), MAX_JOBS); ++i) {
        // When nobody wants the group any more, it ends. But prepared facts are worth something without it.
        jobs_.run(JobPrio::BACKGROUND, [this, load, group = std::weak_ptr{ret.state_}, keep = load ? nullptr : ret.state_] {
            for (auto state = group.lock(); state && !closing_; state = group.lock()) {
                const usize next = state->next.fetch_add(1);
                if (next >= state->entries.size()) {
                    return;
                }
                lookUp(state, next, load);
            }
        });
    }
    return ret;
}

void Assets::lookUp(const std::shared_ptr<AssetGroup::State>& group, usize number, bool load) {
    const FileName name{group->entries[number].name};  // Nobody changes it.
    const auto file = fileOf(name.text);
    std::vector<AssetHnd<Asset>> found;
    bool is_there = false;
    const auto add = [&](cook::Kind kind, std::string_view as_name) {
        is_there = true;
        if (load) {
            found.push_back(AssetHnd<Asset>{request({.kind = kind, .name = as_name, .user = "a group"})});
        }
    };
    if (!assets::MaterialReader::isInModel(name.text)) {
        if (const auto mistake = assets::MaterialReader::mistakeIn(name.text); mistake.empty()) {
            add(cook::Kind::MATERIAL, name.text);
        } else {
            MLE_E("{}", mistake);
        }
    } else if (const auto front = fronts_.get(file); !front || fronts_.check(front)) {
        const auto again = [this, number, load, weak = std::weak_ptr{group}, keep = load ? nullptr : group] {
            if (const auto state = weak.lock()) {
                lookUp(state, number, load);
            }
        };
        fronts_.whenCooked(file, again, true);  // The old one may not have everything.
        return;
    } else if (front->error.empty()) {
        for (const auto kind : {cook::Kind::MESH, cook::Kind::CLIP, cook::Kind::TEXTURE, cook::Kind::MATERIAL}) {
            const auto* const part = front->find(name.part(), kind);
            const bool needs_name = kind == cook::Kind::TEXTURE || kind == cook::Kind::MATERIAL;
            if (part != nullptr && (!needs_name || part->name == name.part())) {
                add(kind, name.text);
            }
        }
        for (const auto& part : front->file.parts()) {
            if (name.part().empty() && (part.kind() == cook::Kind::MESH || part.kind() == cook::Kind::CLIP)) {
                add(part.kind(), fmt::format("{}#{}", name.text, part.name));
            }
        }
        if (!is_there) {
            MLE_E("{}\n{}", front->mistakeIn(name.part(), cook::Kind::MESH), front->file.whyMissing(name.part(), cook::Kind::CLIP));
        }
    }
    const std::scoped_lock lock{group->mutex};
    auto& entry = group->entries[number];
    entry.assets = std::move(found);
    entry.has_failed = !is_there;
    entry.is_known = true;
}
}  // namespace mle
