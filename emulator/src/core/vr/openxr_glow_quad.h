// SPDX-FileCopyrightText: Copyright 2026 shadPS4 Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <mutex>
#include <optional>
#include <vector>

#include <openxr/openxr.h>

#include "core/vr/openxr_host.h"

namespace Core::Vr {

/// A small soft white glow in the room (17 Dec: the charging handle / slide to pull, as
/// TARGET ACQUIRED VR shows it): a quad layer of its own over the title's frames, turned to
/// face the head. Whatever goes wrong here costs the glow, never a frame.
class GlowQuad {
public:
    explicit GlowQuad(bool as_counter = false)
        : counter{as_counter}, side{as_counter ? 128u : 64u} {}

    /// From the controller thread: where the glow is (in the local space), or none.
    void Set(const std::optional<XrVector3f>& where);
    /// Instead of the glow, a number (17 Dec: the rounds in the magazine in the hand), white
    /// on a dark tag; changed whenever it changes. Call before it is first shown.
    void UseAsCounter() {
        counter = true;
    }
    void SetCount(int value) {
        std::scoped_lock lock{where_mutex};
        count = value;
    }

    /// Between xrBeginFrame and xrEndFrame, on the frame thread: the layer to add, or nothing.
    /// `head`: where the head is in `space`.
    const XrCompositionLayerBaseHeader* Layer(XrSession session, XrSpace space,
                                              const XrVector3f& head,
                                              const OpenXrHost::Graphics& graphics,
                                              std::mutex& queue_mutex);
    /// Before the session goes.
    void Destroy(const OpenXrHost::Graphics& graphics, std::mutex& queue_mutex);

private:
    bool Create(XrSession session, const OpenXrHost::Graphics& graphics, std::mutex& queue_mutex);
    bool Upload(const OpenXrHost::Graphics& graphics, std::mutex& queue_mutex);
    void DrawGlow();
    void DrawCount(int value);

    bool counter{};
    u32 side{64}; // the picture's width and height
    int count{};
    int drawn_count{-1};
    std::mutex where_mutex;
    std::optional<XrVector3f> where;

    XrSwapchain swapchain{XR_NULL_HANDLE};
    std::vector<VkImage> images;
    bool bgra{};
    vk::Buffer staging;
    vk::DeviceMemory memory;
    u8* mapped{};
    vk::CommandPool pool;
    vk::CommandBuffer cmdbuf;
    vk::Fence fence;
    bool submitted{};
    bool failed{};
    bool uploaded{};
    XrCompositionLayerQuad layer{XR_TYPE_COMPOSITION_LAYER_QUAD};
};

} // namespace Core::Vr
