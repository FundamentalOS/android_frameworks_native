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

#include "LayerAnimator.h"

#include <algorithm>

namespace android::surfaceflinger::frontend {

namespace {
// More than any transition needs. The requests come from other processes.
constexpr size_t kMaxFollowers = 16;
constexpr size_t kMaxAnimations = 32;
} // namespace

bool LayerAnimator::start(const WindowAnimationSpec& spec, std::vector<WindowFollower> followers) {
    if (!spec.isValid() || followers.empty() || followers.size() > kMaxFollowers) return false;
    for (size_t i = 0; i < followers.size(); i++) {
        if (!followers[i].isValid()) return false;
        for (size_t j = 0; j < i; j++) {
            if (followers[i].layerId == followers[j].layerId) return false;
        }
    }

    const auto hasSameId = [&](const Entry& entry) { return entry.id == spec.id; };
    if (mAnimations.size() >= kMaxAnimations &&
        std::none_of(mAnimations.begin(), mAnimations.end(), hasSameId)) {
        return false;
    }

    endIf(EndReason::Replaced, hasSameId);
    for (const WindowFollower& follower : followers) {
        removeFollower(follower.layerId, EndReason::Replaced);
    }
    mAnimations.push_back({spec.id, WindowAnimation(spec), std::move(followers)});
    return true;
}

bool LayerAnimator::retarget(uint64_t id, const FloatRect& target) {
    for (Entry& entry : mAnimations) {
        if (entry.id == id) return entry.animation.retarget(target);
    }
    return false;
}

void LayerAnimator::cancel(uint64_t id) {
    endIf(EndReason::Canceled, [&](const Entry& entry) { return entry.id == id; });
}

void LayerAnimator::onLayerDestroyed(uint32_t layerId) {
    removeFollower(layerId, EndReason::LayersGone);
}

void LayerAnimator::removeFollower(uint32_t layerId, EndReason reason) {
    for (Entry& entry : mAnimations) {
        std::erase_if(entry.followers,
                      [&](const WindowFollower& f) { return f.layerId == layerId; });
    }
    endIf(reason, [](const Entry& entry) { return entry.followers.empty(); });
}

template <typename Predicate>
void LayerAnimator::endIf(EndReason reason, Predicate predicate) {
    std::erase_if(mAnimations, [&](const Entry& entry) {
        if (!predicate(entry)) return false;
        mEnds.push_back({entry.id, reason, entry.animation.getState()});
        return true;
    });
}

std::vector<WindowFollowerState> LayerAnimator::advanceTo(int64_t presentTimeNs) {
    std::vector<WindowFollowerState> layers;
    for (Entry& entry : mAnimations) {
        entry.animation.advanceTo(presentTimeNs);
        for (const WindowFollower& follower : entry.followers) {
            layers.push_back(entry.animation.apply(follower));
        }
    }
    endIf(EndReason::Arrived, [](const Entry& entry) { return entry.animation.isFinished(); });
    return layers;
}

} // namespace android::surfaceflinger::frontend
