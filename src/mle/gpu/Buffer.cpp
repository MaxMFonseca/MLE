#include "Buffer.h"

#include "Gpu.h"
#include "mle/core/Logger.h"
#include "mle/utils/String.h"

namespace mle {
Expected<BufferHnd> Buffer::create(const BufferCI& ci, Kind kind) {
    auto& gpu = Gpu::i();
    MLE_CHECK(!ci.name.empty(), "a buffer needs a name");
    if (const u64 max_size = gpu.card().props13.maxBufferSize; ci.size == 0 || ci.size > max_size) {
        MLE_E("Buffer '{}' cannot have {} bytes. 1 to {} are possible.", ci.name, ci.size, max_size);
        return std::unexpected(Result::INVALID_ARGUMENT);
    }

    using enum vk::BufferUsageFlagBits;
    // A driver does not care how many of these there are.
    vk::BufferUsageFlags usage = eTransferSrc | eTransferDst | eStorageBuffer | eUniformBuffer | eIndexBuffer | eIndirectBuffer | eShaderDeviceAddress;
    VmaAllocationCreateInfo memory{};
    memory.usage = VMA_MEMORY_USAGE_AUTO;
    memory.requiredFlags = VK_MEMORY_PROPERTY_HOST_COHERENT_BIT;  // What is written is visible without a flush.
    switch (kind) {
        case Kind::GPU:
            memory.requiredFlags = 0;
            break;
        case Kind::READBACK:
            memory.flags = VMA_ALLOCATION_CREATE_MAPPED_BIT | VMA_ALLOCATION_CREATE_HOST_ACCESS_RANDOM_BIT;
            memory.usage = VMA_MEMORY_USAGE_AUTO_PREFER_HOST;
            break;
        case Kind::FRAME:  // On the card if a part of its memory is visible for the CPU.
            memory.flags = VMA_ALLOCATION_CREATE_MAPPED_BIT | VMA_ALLOCATION_CREATE_HOST_ACCESS_SEQUENTIAL_WRITE_BIT;
            break;
        case Kind::STAGING:  // Few and large: in blocks of VMA they would lock up to 256 MB more of the system's memory.
            memory.flags = VMA_ALLOCATION_CREATE_MAPPED_BIT | VMA_ALLOCATION_CREATE_HOST_ACCESS_SEQUENTIAL_WRITE_BIT;
            memory.flags |= VMA_ALLOCATION_CREATE_DEDICATED_MEMORY_BIT;
            memory.usage = VMA_MEMORY_USAGE_AUTO_PREFER_HOST;
            usage = eTransferSrc;
            break;
    }

    const auto families = gpu.families();
    const vk::BufferCreateInfo info{
        .size = ci.size,
        .usage = usage,
        .sharingMode = families.size() > 1 ? vk::SharingMode::eConcurrent : vk::SharingMode::eExclusive,
        .queueFamilyIndexCount = as<u32>(families.size()),
        .pQueueFamilyIndices = families.data(),
    };
    BufferHnd ret{new Buffer(ci)};  // The constructor is private
    VkBuffer buffer = nullptr;
    VmaAllocationInfo result{};
    const auto res = vk::Result{vmaCreateBufferWithAlignment(gpu.allocator(), info, &memory, ADDRESS_ALIGNMENT, &buffer, &ret->allocation_, &result)};
    if (res != vk::Result::eSuccess) {
        MLE_E("No memory for buffer '{}' with {}: {}", ci.name, bytesToString(ci.size), vk::to_string(res));
        return std::unexpected(gpu.failed(res));
    }
    ret->buffer_ = buffer;
    ret->mapped_ = static_cast<u8*>(result.pMappedData);
    if (usage & eShaderDeviceAddress) {
        ret->address_ = gpu.device().getBufferAddress({.buffer = buffer});
    }
    gpu.setName(ret->buffer_, ci.name);
    vmaSetAllocationName(gpu.allocator(), ret->allocation_, ci.name.c_str());
    return ret;
}

void Buffer::destroyNow(BufferHnd buffer) {
    if (buffer) {
        vmaDestroyBuffer(Gpu::i().allocator(), buffer->buffer_, buffer->allocation_);
        buffer->buffer_ = nullptr;
    }
}

Buffer::~Buffer() {
    if (buffer_ && Gpu::running()) {  // Otherwise shutdown() has complained about it.
        auto& gpu = Gpu::i();
        gpu.retire([allocator = gpu.allocator(), buffer = buffer_, allocation = allocation_] { vmaDestroyBuffer(allocator, buffer, allocation); },
                   {last_upload_.load(std::memory_order_acquire)});
    }
}

bool Buffer::ready() const {
    return Gpu::i().ready(first_upload_);
}
}  // namespace mle
