/*
 * Copyright (C) 2026-2027 FundamentalOS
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

#include "WindowAnimationHandler.h"

#include <algorithm>
#include <utility>

namespace android::surfaceflinger::frontend {

namespace {

using gui::IWindowAnimationListener;

FloatRect toRect(const gui::WindowAnimation::Bounds& b) {
    return FloatRect(b.left, b.top, b.right, b.bottom);
}

SpringParams toSpring(const gui::WindowAnimation::Spring& s) {
    return {.stiffness = s.stiffness, .dampingRatio = s.dampingRatio};
}

WindowAnimationSpec::Tracking toTracking(gui::WindowAnimation::Tracking tracking) {
    switch (tracking) {
        case gui::WindowAnimation::Tracking::TOP:
            return WindowAnimationSpec::Tracking::Top;
        case gui::WindowAnimation::Tracking::CENTER:
            break;
        case gui::WindowAnimation::Tracking::BOTTOM:
            return WindowAnimationSpec::Tracking::Bottom;
    }
    return WindowAnimationSpec::Tracking::Center;
}

WindowFollower::Fit toFit(gui::WindowAnimation::Fit fit) {
    switch (fit) {
        case gui::WindowAnimation::Fit::CROP:
            break;
        case gui::WindowAnimation::Fit::CROP_CENTER:
            return WindowFollower::Fit::CropCenter;
        case gui::WindowAnimation::Fit::FILL:
            return WindowFollower::Fit::Fill;
    }
    return WindowFollower::Fit::Crop;
}

IWindowAnimationListener::EndReason toReason(LayerAnimator::EndReason reason) {
    switch (reason) {
        case LayerAnimator::EndReason::Arrived:
            return IWindowAnimationListener::EndReason::ARRIVED;
        case LayerAnimator::EndReason::Canceled:
            return IWindowAnimationListener::EndReason::CANCELED;
        case LayerAnimator::EndReason::Replaced:
            return IWindowAnimationListener::EndReason::REPLACED;
        case LayerAnimator::EndReason::LayersGone:
            return IWindowAnimationListener::EndReason::LAYERS_GONE;
    }
}

gui::WindowAnimation::State toState(const WindowAnimation::State& s) {
    gui::WindowAnimation::State state;
    state.bounds.left = s.rect.left;
    state.bounds.top = s.rect.top;
    state.bounds.right = s.rect.right;
    state.bounds.bottom = s.rect.bottom;
    state.progress = s.progress;
    state.velocityX = s.velocityX;
    state.velocityY = s.velocityY;
    state.velocitySize = s.velocitySize;
    return state;
}

} // namespace

ResolvedWindowAnimationCommand resolveWindowAnimationCommand(
        const gui::WindowAnimationCommand& command,
        const std::function<uint32_t(const sp<IBinder>&)>& getLayerId) {
    const gui::WindowAnimation& animation = command.animation;
    ResolvedWindowAnimationCommand resolved{.type = command.type,
                                            .token = command.token,
                                            .listener = command.listener,
                                            .target = toRect(command.target)};
    if (command.type != ResolvedWindowAnimationCommand::Type::Start) return resolved;

    resolved.spec = {.start = toRect(animation.start),
                     .target = toRect(animation.target),
                     .tracking = toTracking(animation.tracking),
                     .springX = toSpring(animation.springX),
                     .springY = toSpring(animation.springY),
                     .springSize = toSpring(animation.springSize),
                     .velocityX = animation.velocityX,
                     .velocityY = animation.velocityY,
                     .velocitySize = animation.velocitySize};
    if (animation.startTimeNanos > 0) resolved.spec.startTimeNs = animation.startTimeNanos;

    resolved.followers.reserve(animation.followers.size());
    for (const gui::WindowAnimation::Follower& f : animation.followers) {
        resolved.followers.push_back({.layerId = getLayerId(f.layer),
                                      .content = toRect(f.content),
                                      .fit = toFit(f.fit),
                                      .startAlpha = f.startAlpha,
                                      .endAlpha = f.endAlpha,
                                      .alphaStart = f.alphaStart,
                                      .alphaEnd = f.alphaEnd,
                                      .alphaExponent = f.alphaExponent,
                                      .startRadius = f.startRadius,
                                      .endRadius = f.endRadius,
                                      .scaleRadius = f.scaleRadius});
    }
    return resolved;
}

void WindowAnimationHandler::apply(ResolvedWindowAnimationCommand&& command) {
    if (command.type == ResolvedWindowAnimationCommand::Type::Start) {
        start(std::move(command));
        return;
    }

    collectEnds();
    const auto client = std::find_if(mClients.begin(), mClients.end(),
                                     [&](const Client& c) { return c.token == command.token; });
    // It may have ended while the command was on its way.
    if (client == mClients.end()) return;
    if (command.type == ResolvedWindowAnimationCommand::Type::Retarget) {
        mAnimator.retarget(client->id, command.target);
    } else {
        mAnimator.cancel(client->id);
    }
}

void WindowAnimationHandler::start(ResolvedWindowAnimationCommand&& command) {
    collectEnds();
    const auto old = std::find_if(mClients.begin(), mClients.end(),
                                  [&](const Client& c) { return c.token == command.token; });
    command.spec.id = old == mClients.end() ? ++mLastId : old->id;
    // Without a token nobody could change it, or everybody without one.
    if (!command.token || !mAnimator.start(command.spec, std::move(command.followers))) {
        if (command.listener) {
            mCallbacks.push_back({command.listener, IWindowAnimationListener::EndReason::REJECTED,
                                  gui::WindowAnimation::State()});
        }
        return;
    }
    // Before the new client, which can have the same id as one that was replaced.
    collectEnds();
    mClients.push_back({command.spec.id, std::move(command.token), std::move(command.listener)});
}

void WindowAnimationHandler::collectEnds() {
    for (const LayerAnimator::End& end : mAnimator.takeEnds()) {
        const auto client = std::find_if(mClients.begin(), mClients.end(),
                                         [&](const Client& c) { return c.id == end.id; });
        if (client == mClients.end()) continue;
        if (client->listener) {
            mCallbacks.push_back(
                    {std::move(client->listener), toReason(end.reason), toState(end.state)});
        }
        mClients.erase(client);
    }
}

std::vector<WindowAnimationHandler::Callback> WindowAnimationHandler::takeCallbacks() {
    collectEnds();
    return std::exchange(mCallbacks, {});
}

} // namespace android::surfaceflinger::frontend
