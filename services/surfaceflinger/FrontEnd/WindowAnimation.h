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

#include <cstdint>
#include <optional>
#include <vector>

#include <ui/FloatRect.h>

#include "Spring.h"

namespace android::surfaceflinger::frontend {

// The path of a rectangle that springs from one place to another. All coordinates are those of the
// parent of the layers that follow it.
struct WindowAnimationSpec {
    // The edge or center that the vertical spring moves. The rectangle grows away from it.
    enum class Tracking { Top, Center, Bottom };

    uint64_t id = 0;
    FloatRect start;
    FloatRect target;
    Tracking tracking = Tracking::Center;

    SpringParams springX;
    SpringParams springY;
    SpringParams springSize;

    float velocityX = 0.f;    // pixels per second
    float velocityY = 0.f;    // pixels per second
    float velocitySize = 0.f; // share of the whole change of size per second

    // When the start rectangle was, or would have been, on the screen. If it is not set, the first
    // frame shows the start rectangle.
    std::optional<int64_t> startTimeNs;

    // Whether all values are in a range in which the animation can not produce values that a layer
    // can not have. The values come from other processes.
    bool isValid() const;
};

// How one layer is drawn into the rectangle.
struct WindowFollower {
    enum class Fit {
        // Keep the proportions of the content and crop the bottom or right of what does not fit.
        Crop,
        // Like Crop, but crop the same from both sides.
        CropCenter,
        // Stretch the content.
        Fill,
    };

    uint32_t layerId = 0;
    FloatRect content; // the part of the layer that fills the rectangle, in its coordinates
    Fit fit = Fit::Crop;

    // The alpha changes while the progress of the size goes from alphaStart to alphaEnd. An
    // exponent above one begins slowly.
    float startAlpha = 1.f;
    float endAlpha = 1.f;
    float alphaStart = 0.f;
    float alphaEnd = 1.f;
    float alphaExponent = 1.f;

    // The corner radius as it looks on the screen, or in the coordinates of the layer, which are
    // scaled with it.
    float startRadius = 0.f;
    float endRadius = 0.f;
    bool scaleRadius = false;

    bool isValid() const;
};

// What a layer needs to be drawn in one frame.
struct WindowFollowerState {
    uint32_t layerId = 0;
    float x = 0.f;
    float y = 0.f;
    float scaleX = 1.f;
    float scaleY = 1.f;
    FloatRect crop; // in the coordinates of the layer
    float alpha = 1.f;
    float cornerRadius = 0.f; // in the coordinates of the layer
};

class WindowAnimation {
public:
    // What somebody who takes the animation over needs to continue it.
    struct State {
        FloatRect rect;
        float progress = 0.f; // of the size
        float velocityX = 0.f;
        float velocityY = 0.f;
        float velocitySize = 0.f;
    };

    explicit WindowAnimation(const WindowAnimationSpec&);

    // Moves to the time at which the next frame will be on the screen.
    void advanceTo(int64_t presentTimeNs);
    // Continues to another place without a jump in position, size or speed. Returns false, and
    // changes nothing, if the target is not valid.
    bool retarget(const FloatRect& target);

    bool isFinished() const { return mFinished; }
    State getState() const;
    WindowFollowerState apply(const WindowFollower&) const;

private:
    float trackedY(const FloatRect&) const;
    FloatRect currentRect() const;
    float progress() const { return static_cast<float>(mSize.value()); }

    WindowAnimationSpec::Tracking mTracking;
    FloatRect mStart;
    FloatRect mTarget;
    Spring mX;
    Spring mY;
    Spring mSize; // from 0 to 1
    // How far alpha and corners are. It follows the size, but never goes back, so that a window
    // that has faded out does not come back if the target changes.
    float mLook = 0.f;
    std::optional<int64_t> mLastTimeNs;
    int64_t mElapsedNs = 0;
    bool mSeen = false; // Whether there was a first frame.
    bool mFinished = false;
};

} // namespace android::surfaceflinger::frontend
