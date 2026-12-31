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

#pragma once

#include <SkImage.h>
#include <SkImageInfo.h>
#include <SkRect.h>
#include <renderengine/DisplaySettings.h>
#include <renderengine/LayerSettings.h>
#include <utils/Timers.h>

#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace android::renderengine::skia {

/**
 * Keeps the blurred images of the last frame, so that a blur is not computed again while nothing
 * behind it changes.
 *
 * What decides is the state from which the content behind the blur is drawn: the display, and every
 * layer below with its geometry, colours and buffer. All of it has to be equal. Pixels are never
 * looked at, and there is no time during which an outdated blur is accepted. When it cannot be
 * told whether a layer has changed, it counts as changed.
 *
 * Not thread safe.
 */
class UnchangedBlurCache {
public:
    /** Everything that decides what is behind a blurred layer. */
    struct Scene {
        const DisplaySettings& display;
        const SkImageInfo& target;
        // Depends on all layers, also on those above the blur, and dims the ones below.
        float maxLayerWhitePoint;
        std::span<const LayerSettings> layersBelow;
    };

    /** The blurred images of one layer. */
    class Entry {
    public:
        /** Returns the image blurred with this radius, or null if it has to be computed. */
        sk_sp<SkImage> find(uint32_t radius);

        /** Keeps an image. Nothing may draw into its texture afterwards. */
        void add(uint32_t radius, sk_sp<SkImage> image);

        /** What BlurFilter::generateImage() keeps for a blur with another radius. */
        std::vector<sk_sp<SkImage>>& downscaledInput() { return mDownscaledInput; }

    private:
        friend class UnchangedBlurCache;

        struct Source {
            DisplaySettings display;
            SkImageInfo target;
            float maxLayerWhitePoint;
            SkRect blurRect;
            // Without their buffers, which would otherwise stay allocated because of this copy.
            std::vector<LayerSettings> layers;
            std::vector<uint64_t> bufferIds = {};

            bool operator==(const Source& other) const;
        };

        struct Image {
            uint32_t radius;
            sk_sp<SkImage> image;
            bool usedInFrame;
        };

        std::string mDisplayId;
        uint32_t mLayerId = 0;
        std::optional<Source> mSource;
        std::vector<Image> mImages;
        std::vector<sk_sp<SkImage>> mDownscaledInput;
        nsecs_t mLastUsed = 0;
        bool mUsedInFrame = false;
    };

    /**
     * Returns the entry of a blurred layer, emptied if anything behind the layer has changed.
     * Returns null if the blur has to be computed and must not be kept. The pointer is valid until
     * the next call to any function of this class.
     */
    Entry* prepare(const Scene& scene, uint32_t layerId, const SkRect& blurRect, nsecs_t now);

    /**
     * Drops what the frame that was just drawn on this display did not use. While a radius is
     * animated, this leaves only its last image.
     */
    void endFrame(const std::string& displayId, nsecs_t now);

    void clear() { mEntries.clear(); }

    size_t size() const { return mEntries.size(); }

private:
    // There are rarely more than two blurred layers, so a search through a vector is enough.
    std::vector<Entry> mEntries;
};

} // namespace android::renderengine::skia
