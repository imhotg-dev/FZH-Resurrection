// SPDX-FileCopyrightText: Copyright 2026 shadPS4 Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#include <algorithm>
#include <cmath>
#include <vector>

#include "common/logging/log.h"
#include "core/vr/openxr_count_text.h"
#include "core/vr/openxr_glow_quad.h"

#define XR_USE_GRAPHICS_API_VULKAN
#include <openxr/openxr_platform.h>

namespace Core::Vr {

namespace {

// How big it is in the room, metres.
constexpr float Size = 0.07f;

} // namespace

void GlowQuad::Set(const std::optional<XrVector3f>& at) {
    std::scoped_lock lock{where_mutex};
    where = at;
}

const XrCompositionLayerBaseHeader* GlowQuad::Layer(XrSession session, XrSpace space,
                                                    const XrVector3f& head,
                                                    const OpenXrHost::Graphics& graphics,
                                                    std::mutex& queue_mutex) {
    std::optional<XrVector3f> at;
    int wanted_count = 0;
    {
        std::scoped_lock lock{where_mutex};
        at = where;
        wanted_count = count;
    }
    if (failed || space == XR_NULL_HANDLE || !at) {
        return nullptr;
    }
    if (swapchain == XR_NULL_HANDLE) {
        if (!Create(session, graphics, queue_mutex)) {
            Destroy(graphics, queue_mutex);
            failed = true;
            LOG_ERROR(Core_Vr, "The charging handle's glow cannot be shown: left out for this run");
            return nullptr;
        }
    }
    if (submitted) {
        if (graphics.device.getFenceStatus(fence) != vk::Result::eSuccess) {
            return nullptr;
        }
        submitted = false;
    }
    if (counter && wanted_count != drawn_count) {
        DrawCount(wanted_count);
        drawn_count = wanted_count;
        uploaded = false;
    }
    if (!uploaded) {
        if (!Upload(graphics, queue_mutex)) {
            return nullptr;
        }
        uploaded = true;
        return nullptr; // shown from the next frame, once the picture is there
    }

    // Turned to face the head: pitch about x, then yaw about y (+Z of the quad to the head).
    const float dx = head.x - at->x, dy = head.y - at->y, dz = head.z - at->z;
    const float length = std::max(std::sqrt(dx * dx + dy * dy + dz * dz), 1e-4f);
    const float pitch = -std::asin(std::clamp(dy / length, -1.0f, 1.0f));
    const float yaw = std::atan2(dx, dz);
    const float sy = std::sin(yaw / 2.0f), cy = std::cos(yaw / 2.0f);
    const float sp = std::sin(pitch / 2.0f), cp = std::cos(pitch / 2.0f);
    // yaw * pitch
    layer.pose.orientation = {cy * sp, sy * cp, -sy * sp, cy * cp};
    layer.pose.position = *at;
    layer.layerFlags = XR_COMPOSITION_LAYER_BLEND_TEXTURE_SOURCE_ALPHA_BIT;
    layer.space = space;
    layer.eyeVisibility = XR_EYE_VISIBILITY_BOTH;
    layer.subImage.swapchain = swapchain;
    layer.subImage.imageRect = {{0, 0}, {static_cast<int32_t>(side), static_cast<int32_t>(side)}};
    layer.subImage.imageArrayIndex = 0;
    layer.size = counter ? XrExtent2Df{0.03f, 0.03f} : XrExtent2Df{Size, Size};
    return reinterpret_cast<const XrCompositionLayerBaseHeader*>(&layer);
}

void GlowQuad::DrawGlow() {
    // A soft white disc, brightest in the middle (premultiplied: colour = alpha).
    for (u32 y = 0; y < side; ++y) {
        for (u32 x = 0; x < side; ++x) {
            const float fx = (static_cast<float>(x) + 0.5f) / side * 2.0f - 1.0f;
            const float fy = (static_cast<float>(y) + 0.5f) / side * 2.0f - 1.0f;
            const float r = std::sqrt(fx * fx + fy * fy);
            const float ring = std::clamp(1.0f - r, 0.0f, 1.0f);
            const float a = std::clamp(ring * ring * 1.6f + (r < 0.35f ? 0.4f : 0.0f), 0.0f, 1.0f);
            const u8 v = static_cast<u8>(a * 255.0f + 0.5f);
            u8* p = mapped + (vk::DeviceSize{y} * side + x) * 4;
            p[0] = v;
            p[1] = v;
            p[2] = v;
            p[3] = v;
        }
    }
}

void GlowQuad::DrawCount(int value) {
    value = std::clamp(value, 0, 99);
    // Smooth bold digits in red on a soft rounded dark tag (17 Dec, G: the dot digits looked
    // "dot matrixy"; "maybe have that in red"). Premultiplied alpha.
    std::vector<u8> cover(static_cast<size_t>(side) * side);
    if (RenderCountText(value, side, cover.data())) {
        const float s = static_cast<float>(side);
        const float half_w = value >= 10 ? s * 0.40f : s * 0.27f, half_h = s * 0.30f,
                    radius = s * 0.12f;
        for (u32 y = 0; y < side; ++y) {
            for (u32 x = 0; x < side; ++x) {
                // The tag: a rounded box, its edge softened over a pixel and a half.
                const float px = std::abs(static_cast<float>(x) + 0.5f - s * 0.5f) -
                                 (half_w - radius);
                const float py = std::abs(static_cast<float>(y) + 0.5f - s * 0.5f) -
                                 (half_h - radius);
                const float outside = std::hypot(std::max(px, 0.0f), std::max(py, 0.0f)) +
                                      std::min(std::max(px, py), 0.0f) - radius;
                const float tag = std::clamp(0.5f - outside / 1.5f, 0.0f, 1.0f) * (150.0f / 255.0f);
                const float ink = cover[y * side + x] / 255.0f;
                // Red ink over the dark tag.
                const float a = ink + tag * (1.0f - ink);
                u8* p = mapped + (vk::DeviceSize{y} * side + x) * 4;
                p[0] = static_cast<u8>(std::lround(255.0f * ink));       // r
                p[1] = static_cast<u8>(std::lround(40.0f * ink));        // g
                p[2] = static_cast<u8>(std::lround(40.0f * ink));        // b
                p[3] = static_cast<u8>(std::lround(255.0f * a));
            }
        }
        return;
    }
    // Fallback: 5x7 dot digits, each dot 4 pixels, on a dark tag (premultiplied).
    static constexpr u8 Font[10][7] = {
        {0x0e, 0x11, 0x13, 0x15, 0x19, 0x11, 0x0e}, {0x04, 0x0c, 0x04, 0x04, 0x04, 0x04, 0x0e},
        {0x0e, 0x11, 0x01, 0x02, 0x04, 0x08, 0x1f}, {0x1e, 0x01, 0x01, 0x0e, 0x01, 0x01, 0x1e},
        {0x02, 0x06, 0x0a, 0x12, 0x1f, 0x02, 0x02}, {0x1f, 0x10, 0x1e, 0x01, 0x01, 0x11, 0x0e},
        {0x06, 0x08, 0x10, 0x1e, 0x11, 0x11, 0x0e}, {0x1f, 0x01, 0x02, 0x04, 0x08, 0x08, 0x08},
        {0x0e, 0x11, 0x11, 0x0e, 0x11, 0x11, 0x0e}, {0x0e, 0x11, 0x11, 0x0f, 0x01, 0x02, 0x0c}};
    value = std::clamp(value, 0, 99);
    const int digits[2] = {value / 10, value % 10};
    const int n = value >= 10 ? 2 : 1;
    constexpr int Dot = 4, Gap = 4;
    const int width = n * 5 * Dot + (n - 1) * Gap;
    const int left = (static_cast<int>(side) - width) / 2;
    const int top = (static_cast<int>(side) - 7 * Dot) / 2;
    for (u32 y = 0; y < side; ++y) {
        for (u32 x = 0; x < side; ++x) {
            u8 rgb = 0;
            u8 alpha = 0;
            const int ix = static_cast<int>(x), iy = static_cast<int>(y);
            if (ix >= left - 6 && ix < left + width + 6 && iy >= top - 6 && iy < top + 7 * Dot + 6) {
                alpha = 170; // the tag
            }
            for (int d = 0; d < n; ++d) {
                const int cx = ix - (left + d * (5 * Dot + Gap));
                const int cy = iy - top;
                if (cx >= 0 && cx < 5 * Dot && cy >= 0 && cy < 7 * Dot &&
                    (Font[digits[2 - n + d]][cy / Dot] >> (4 - cx / Dot)) & 1) {
                    rgb = 255;
                    alpha = 255;
                }
            }
            u8* p = mapped + (vk::DeviceSize{y} * side + x) * 4;
            p[0] = rgb;
            p[1] = rgb;
            p[2] = rgb;
            p[3] = alpha;
        }
    }
}

bool GlowQuad::Create(XrSession session, const OpenXrHost::Graphics& graphics,
                      std::mutex& queue_mutex) {
    uint32_t count = 0;
    xrEnumerateSwapchainFormats(session, 0, &count, nullptr);
    std::vector<int64_t> formats(count);
    xrEnumerateSwapchainFormats(session, count, &count, formats.data());
    int64_t format = 0;
    for (const vk::Format wanted : {vk::Format::eR8G8B8A8Srgb, vk::Format::eB8G8R8A8Srgb}) {
        if (std::ranges::find(formats, static_cast<int64_t>(wanted)) != formats.end()) {
            format = static_cast<int64_t>(wanted);
            bgra = wanted == vk::Format::eB8G8R8A8Srgb;
            break;
        }
    }
    if (format == 0) {
        return false;
    }
    XrSwapchainCreateInfo info{XR_TYPE_SWAPCHAIN_CREATE_INFO};
    info.usageFlags = XR_SWAPCHAIN_USAGE_COLOR_ATTACHMENT_BIT | XR_SWAPCHAIN_USAGE_TRANSFER_DST_BIT;
    info.format = format;
    info.sampleCount = 1;
    info.width = side;
    info.height = side;
    info.faceCount = 1;
    info.arraySize = 1;
    info.mipCount = 1;
    XrResult result;
    std::vector<XrSwapchainImageVulkanKHR> listed;
    {
        std::scoped_lock lock{queue_mutex};
        result = xrCreateSwapchain(session, &info, &swapchain);
        if (XR_SUCCEEDED(result)) {
            uint32_t image_count = 0;
            xrEnumerateSwapchainImages(swapchain, 0, &image_count, nullptr);
            listed.assign(image_count, {XR_TYPE_SWAPCHAIN_IMAGE_VULKAN_KHR});
            result = xrEnumerateSwapchainImages(
                swapchain, image_count, &image_count,
                reinterpret_cast<XrSwapchainImageBaseHeader*>(listed.data()));
        }
    }
    if (XR_FAILED(result) || listed.empty()) {
        return false;
    }
    images.clear();
    for (const auto& image : listed) {
        images.push_back(image.image);
    }

    const vk::Device device = graphics.device;
    const auto [buffer_result, buffer] = device.createBuffer(vk::BufferCreateInfo{
        .size = (vk::DeviceSize{side} * side * 4),
        .usage = vk::BufferUsageFlagBits::eTransferSrc,
        .sharingMode = vk::SharingMode::eExclusive,
    });
    if (buffer_result != vk::Result::eSuccess) {
        return false;
    }
    staging = buffer;
    const vk::MemoryRequirements needs = device.getBufferMemoryRequirements(staging);
    const vk::PhysicalDeviceMemoryProperties props = graphics.physical_device.getMemoryProperties();
    constexpr auto Wanted =
        vk::MemoryPropertyFlagBits::eHostVisible | vk::MemoryPropertyFlagBits::eHostCoherent;
    u32 type = ~0u;
    for (u32 i = 0; i < props.memoryTypeCount; ++i) {
        if ((needs.memoryTypeBits & (1u << i)) != 0 &&
            (props.memoryTypes[i].propertyFlags & Wanted) == Wanted) {
            type = i;
            break;
        }
    }
    if (type == ~0u) {
        return false;
    }
    const auto [memory_result, allocated] = device.allocateMemory(vk::MemoryAllocateInfo{
        .allocationSize = needs.size,
        .memoryTypeIndex = type,
    });
    if (memory_result != vk::Result::eSuccess) {
        return false;
    }
    memory = allocated;
    if (device.bindBufferMemory(staging, memory, 0) != vk::Result::eSuccess) {
        return false;
    }
    const auto [map_result, pointer] = device.mapMemory(memory, 0, (vk::DeviceSize{side} * side * 4));
    if (map_result != vk::Result::eSuccess) {
        return false;
    }
    mapped = static_cast<u8*>(pointer);
    if (counter) {
        DrawCount(drawn_count < 0 ? 0 : drawn_count);
    } else {
        DrawGlow();
    }

    const auto [pool_result, created_pool] = device.createCommandPool(vk::CommandPoolCreateInfo{
        .flags = vk::CommandPoolCreateFlagBits::eResetCommandBuffer,
        .queueFamilyIndex = graphics.queue_family,
    });
    if (pool_result != vk::Result::eSuccess) {
        return false;
    }
    pool = created_pool;
    const vk::CommandBufferAllocateInfo allocate_info{
        .commandPool = pool,
        .level = vk::CommandBufferLevel::ePrimary,
        .commandBufferCount = 1,
    };
    if (device.allocateCommandBuffers(&allocate_info, &cmdbuf) != vk::Result::eSuccess) {
        return false;
    }
    const auto [fence_result, created_fence] = device.createFence(vk::FenceCreateInfo{});
    if (fence_result != vk::Result::eSuccess) {
        return false;
    }
    fence = created_fence;
    uploaded = false;
    LOG_INFO(Core_Vr, "Charging handle glow: a quad layer of {}x{}", side, side);
    return true;
}

bool GlowQuad::Upload(const OpenXrHost::Graphics& graphics, std::mutex& queue_mutex) {
    uint32_t index = 0;
    XrResult result;
    {
        std::scoped_lock lock{queue_mutex};
        XrSwapchainImageAcquireInfo acquire{XR_TYPE_SWAPCHAIN_IMAGE_ACQUIRE_INFO};
        result = xrAcquireSwapchainImage(swapchain, &acquire, &index);
    }
    if (XR_FAILED(result) || index >= images.size()) {
        return false;
    }
    XrSwapchainImageWaitInfo wait{XR_TYPE_SWAPCHAIN_IMAGE_WAIT_INFO};
    wait.timeout = XR_INFINITE_DURATION;
    const bool waited = XR_SUCCEEDED(xrWaitSwapchainImage(swapchain, &wait));

    const vk::Image target{images[index]};
    constexpr vk::ImageSubresourceRange Color{
        .aspectMask = vk::ImageAspectFlagBits::eColor,
        .levelCount = 1,
        .layerCount = 1,
    };
    (void)cmdbuf.reset();
    (void)cmdbuf.begin(vk::CommandBufferBeginInfo{
        .flags = vk::CommandBufferUsageFlagBits::eOneTimeSubmit,
    });
    const vk::ImageMemoryBarrier2 to_copy{
        .srcStageMask = vk::PipelineStageFlagBits2::eAllCommands,
        .srcAccessMask = vk::AccessFlagBits2::eNone,
        .dstStageMask = vk::PipelineStageFlagBits2::eTransfer,
        .dstAccessMask = vk::AccessFlagBits2::eTransferWrite,
        .oldLayout = vk::ImageLayout::eUndefined,
        .newLayout = vk::ImageLayout::eTransferDstOptimal,
        .srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
        .dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
        .image = target,
        .subresourceRange = Color,
    };
    cmdbuf.pipelineBarrier2(vk::DependencyInfo{
        .imageMemoryBarrierCount = 1,
        .pImageMemoryBarriers = &to_copy,
    });
    cmdbuf.copyBufferToImage(staging, target, vk::ImageLayout::eTransferDstOptimal,
                             vk::BufferImageCopy{
                                 .imageSubresource{
                                     .aspectMask = vk::ImageAspectFlagBits::eColor,
                                     .layerCount = 1,
                                 },
                                 .imageExtent = {side, side, 1},
                             });
    const vk::ImageMemoryBarrier2 to_show{
        .srcStageMask = vk::PipelineStageFlagBits2::eTransfer,
        .srcAccessMask = vk::AccessFlagBits2::eTransferWrite,
        .dstStageMask = vk::PipelineStageFlagBits2::eAllCommands,
        .dstAccessMask = vk::AccessFlagBits2::eColorAttachmentRead |
                         vk::AccessFlagBits2::eShaderRead,
        .oldLayout = vk::ImageLayout::eTransferDstOptimal,
        .newLayout = vk::ImageLayout::eColorAttachmentOptimal,
        .srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
        .dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
        .image = target,
        .subresourceRange = Color,
    };
    cmdbuf.pipelineBarrier2(vk::DependencyInfo{
        .imageMemoryBarrierCount = 1,
        .pImageMemoryBarriers = &to_show,
    });
    (void)cmdbuf.end();

    bool ok = false;
    {
        std::scoped_lock lock{queue_mutex};
        if (waited) {
            (void)graphics.device.resetFences(fence);
            const vk::SubmitInfo submit{
                .commandBufferCount = 1,
                .pCommandBuffers = &cmdbuf,
            };
            ok = graphics.queue.submit(submit, fence) == vk::Result::eSuccess;
            submitted = ok;
        }
        XrSwapchainImageReleaseInfo release{XR_TYPE_SWAPCHAIN_IMAGE_RELEASE_INFO};
        result = xrReleaseSwapchainImage(swapchain, &release);
    }
    return ok && XR_SUCCEEDED(result);
}

void GlowQuad::Destroy(const OpenXrHost::Graphics& graphics, std::mutex& queue_mutex) {
    const vk::Device device = graphics.device;
    if (submitted) {
        (void)device.waitForFences(fence, true, 1'000'000'000);
        submitted = false;
    }
    if (swapchain != XR_NULL_HANDLE) {
        std::scoped_lock lock{queue_mutex};
        xrDestroySwapchain(swapchain);
        swapchain = XR_NULL_HANDLE;
    }
    images.clear();
    if (fence) {
        device.destroyFence(fence);
        fence = nullptr;
    }
    if (pool) {
        device.destroyCommandPool(pool);
        pool = nullptr;
        cmdbuf = nullptr;
    }
    if (staging) {
        device.destroyBuffer(staging);
        staging = nullptr;
    }
    if (memory) {
        device.freeMemory(memory);
        memory = nullptr;
        mapped = nullptr;
    }
    uploaded = false;
}

} // namespace Core::Vr
