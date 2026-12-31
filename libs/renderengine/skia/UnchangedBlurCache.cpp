/*
 * Copyright (C) 2026 FundamentalOS
 *
 * Licensed under the Apache License, Version 2.0 (the "License");
 * you may not use this file except in compliance with the License.
 * You may obtain a copy of the License at
 *
 *      http://www.apache.org/licenses/LICENSE-2.0
 *
 * Unless required by applicable law or agreed to in writing, software
 * distributed under the License is distributed on an "AS IS" BASIS,
 * WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
 * See the License for the specific language governing permissions and
 * limitations under the License.
 */

#include "UnchangedBlurCache.h"

#include <ui/Fence.h>

#include <algorithm>
#include <chrono>

namespace android::renderengine::skia {
namespace {

using namespace std::chrono_literals;

// A display that is no longer drawn, for example because it was removed, never ends a frame again.
// Its images are dropped after this time, when a frame is drawn on another display.
constexpr nsecs_t kAbandonedAfter = std::chrono::nanoseconds(1s).count();

// Whether equal settings mean equal content.
bool isIdentifiable(const LayerSettings& layer) {
    // Replayed drawing commands and effects with their own parameters are not compared.
    if (layer.renderCommandBufferFrameId != 0 || layer.postProcessEffect) {
        return false;
    }
    // This blur is allowed to lag behind its own background, so it can change by itself.
    if (layer.blurThrottlingTargetFps > 0 &&
        (layer.backgroundBlurRadius > 0 || !layer.blurRegions.empty())) {
        return false;
    }
    const Buffer& buffer = layer.source.buffer;
    if (buffer.buffer == nullptr) {
        return true;
    }
    if (buffer.mayChangeInPlace) {
        return false;
    }
    // A buffer is filled again and again. The frame number or the fence tells the fillings apart.
    return buffer.frameNumber != 0 || (buffer.fence != nullptr && buffer.fence->isValid());
}

// The comparison of LayerSettings and DisplaySettings leaves out a few fields that have an
// influence on the pixels.
bool isEqual(const LayerSettings& lhs, const LayerSettings& rhs) {
    return lhs == rhs && lhs.source.buffer.frameNumber == rhs.source.buffer.frameNumber &&
            lhs.geometry.originalBounds == rhs.geometry.originalBounds &&
            lhs.geometry.otherRoundedCornersRadii == rhs.geometry.otherRoundedCornersRadii &&
            lhs.geometry.otherCrop == rhs.geometry.otherCrop &&
            lhs.borderSettings == rhs.borderSettings &&
            lhs.boxShadowSettings == rhs.boxShadowSettings;
}

bool isEqual(const DisplaySettings& lhs, const DisplaySettings& rhs) {
    return lhs == rhs && lhs.tonemapStrategy == rhs.tonemapStrategy &&
            lhs.targetHdrSdrRatio == rhs.targetHdrSdrRatio;
}

} // namespace

bool UnchangedBlurCache::Entry::Source::operator==(const Source& other) const {
    return target == other.target && maxLayerWhitePoint == other.maxLayerWhitePoint &&
            blurRect == other.blurRect && bufferIds == other.bufferIds &&
            isEqual(display, other.display) &&
            std::equal(layers.begin(), layers.end(), other.layers.begin(), other.layers.end(),
                       [](const LayerSettings& lhs, const LayerSettings& rhs) {
                           return isEqual(lhs, rhs);
                       });
}

sk_sp<SkImage> UnchangedBlurCache::Entry::find(uint32_t radius) {
    for (Image& image : mImages) {
        if (image.radius == radius) {
            image.usedInFrame = true;
            return image.image;
        }
    }
    return nullptr;
}

void UnchangedBlurCache::Entry::add(uint32_t radius, sk_sp<SkImage> image) {
    mImages.push_back({.radius = radius, .image = std::move(image), .usedInFrame = true});
}

UnchangedBlurCache::Entry* UnchangedBlurCache::prepare(const Scene& scene, uint32_t layerId,
                                                       const SkRect& blurRect, nsecs_t now) {
    if (!std::all_of(scene.layersBelow.begin(), scene.layersBelow.end(), isIdentifiable)) {
        return nullptr;
    }

    Entry::Source source{.display = scene.display,
                         .target = scene.target,
                         .maxLayerWhitePoint = scene.maxLayerWhitePoint,
                         .blurRect = blurRect,
                         .layers = {scene.layersBelow.begin(), scene.layersBelow.end()}};
    source.bufferIds.reserve(source.layers.size());
    for (LayerSettings& layer : source.layers) {
        auto& buffer = layer.source.buffer.buffer;
        source.bufferIds.push_back(buffer ? buffer->getId() : 0);
        buffer = nullptr;
    }

    auto entry = std::find_if(mEntries.begin(), mEntries.end(), [&](const Entry& candidate) {
        return candidate.mLayerId == layerId && candidate.mDisplayId == scene.display.namePlusId;
    });
    if (entry == mEntries.end()) {
        entry = mEntries.emplace(mEntries.end());
        entry->mDisplayId = scene.display.namePlusId;
        entry->mLayerId = layerId;
    }
    if (entry->mSource != source) {
        entry->mImages.clear();
        entry->mDownscaledInput.clear();
        entry->mSource = std::move(source);
    }
    entry->mLastUsed = now;
    entry->mUsedInFrame = true;
    return &*entry;
}

void UnchangedBlurCache::endFrame(const std::string& displayId, nsecs_t now) {
    std::erase_if(mEntries, [&](const Entry& entry) {
        return entry.mDisplayId == displayId ? !entry.mUsedInFrame
                                             : now - entry.mLastUsed > kAbandonedAfter;
    });
    for (Entry& entry : mEntries) {
        if (entry.mDisplayId == displayId) {
            entry.mUsedInFrame = false;
            std::erase_if(entry.mImages,
                          [](const Entry::Image& image) { return !image.usedInFrame; });
            for (Entry::Image& image : entry.mImages) {
                image.usedInFrame = false;
            }
        }
    }
}

} // namespace android::renderengine::skia
