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
#include <utility>
#include <vector>

#include "WindowAnimation.h"

namespace android::surfaceflinger::frontend {

// Runs window animations inside SurfaceFlinger, so that a busy app can not delay them, and every
// frame shows the window where it should be at the time the frame is on the screen.
//
// This class only computes. It must be used from the main thread.
class LayerAnimator {
public:
    enum class EndReason {
        Arrived,    // The last frame shows it at its target.
        Canceled,   // Somebody called cancel.
        Replaced,   // All its layers, or its id, belong to a newer animation.
        LayersGone, // All its layers were destroyed.
    };
    struct End {
        uint64_t id;
        EndReason reason;
        WindowAnimation::State state; // how to continue it
    };

    // Starts an animation. An animation with the same id is replaced, and layers that follow
    // another animation leave it. Returns false, and changes nothing, if something is not valid.
    bool start(const WindowAnimationSpec&, std::vector<WindowFollower> followers);
    // Returns false if there is no such animation or the target is not valid.
    bool retarget(uint64_t id, const FloatRect& target);
    // Stops an animation where it is.
    void cancel(uint64_t id);
    void onLayerDestroyed(uint32_t layerId);

    // While this is true, a frame is needed at every refresh.
    bool isRunning() const { return !mAnimations.empty(); }
    std::vector<WindowFollowerState> advanceTo(int64_t presentTimeNs);
    // Returns every animation that ended since the last call, for whatever reason.
    std::vector<End> takeEnds() { return std::exchange(mEnds, {}); }

private:
    struct Entry {
        uint64_t id;
        WindowAnimation animation;
        std::vector<WindowFollower> followers;
    };

    void removeFollower(uint32_t layerId, EndReason);
    template <typename Predicate>
    void endIf(EndReason, Predicate);

    std::vector<Entry> mAnimations;
    std::vector<End> mEnds;
};

} // namespace android::surfaceflinger::frontend
