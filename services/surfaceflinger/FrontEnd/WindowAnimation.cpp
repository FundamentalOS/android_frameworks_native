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

#include "WindowAnimation.h"

#include <algorithm>
#include <cmath>

namespace android::surfaceflinger::frontend {

namespace {

// Positions closer than this to the target look the same.
constexpr double kRestPixels = 0.75;
// If no frame was drawn for longer than this, the animation continues from where it was seen last
// instead of jumping ahead.
constexpr int64_t kMaxStepNs = 50'000'000;
// No window animation takes this long. It ends even if its springs never come to rest.
constexpr int64_t kMaxDurationNs = 5'000'000'000;
// From here on, the size has as good as arrived.
constexpr double kSizeArrived = 0.999;
// Sizes that are closer than this are the same.
constexpr float kSameSizePixels = 0.01f;

// A start time that is further before or after the first frame is a mistake.
constexpr int64_t kMaxStartBeforeNs = 1'000'000'000;
constexpr int64_t kMaxStartAfterNs = kMaxStepNs;
// A window can be pulled away from its target before it moves there, but not further than this.
constexpr double kMinProgress = -1.;

// Far more than any display or finger needs, and far less than what a float can not calculate with.
constexpr float kMaxLength = 1e5f;   // pixels
constexpr float kMaxVelocity = 1e6f; // pixels per second
constexpr float kMaxSizeVelocity = 1e3f;

// Is false for NaN.
bool isBetween(float value, float min, float max) {
    return value >= min && value <= max;
}

bool isWithin(float value, float limit) {
    return isBetween(value, -limit, limit);
}

bool isUsable(const FloatRect& r) {
    return isWithin(r.left, kMaxLength) && isWithin(r.top, kMaxLength) &&
            isWithin(r.right, kMaxLength) && isWithin(r.bottom, kMaxLength) &&
            r.getWidth() >= 1.f && r.getHeight() >= 1.f;
}

bool isUsable(const SpringParams& p) {
    return isBetween(p.stiffness, 1.f, 1e5f) && isBetween(p.dampingRatio, 0.01f, 100.f);
}

double lerp(double from, double to, double t) {
    return from + (to - from) * t;
}

double centerX(const FloatRect& r) {
    return (r.left + r.right) / 2.;
}

bool haveSameSize(const FloatRect& a, const FloatRect& b) {
    return std::abs(a.getWidth() - b.getWidth()) < kSameSizePixels &&
            std::abs(a.getHeight() - b.getHeight()) < kSameSizePixels;
}

// kRestPixels as a share of the whole change of size. It can not change by more than its longest side,
// and alpha and radius, which follow the size, need a limit even if it hardly changes.
double restSize(const FloatRect& start, const FloatRect& target) {
    return kRestPixels /
            std::max({std::abs(start.getWidth()), std::abs(start.getHeight()), target.getWidth(),
                      target.getHeight()});
}

} // namespace

bool WindowAnimationSpec::isValid() const {
    return isUsable(start) && isUsable(target) && isUsable(springX) && isUsable(springY) &&
            isUsable(springSize) && isWithin(velocityX, kMaxVelocity) &&
            isWithin(velocityY, kMaxVelocity) && isWithin(velocitySize, kMaxSizeVelocity);
}

bool WindowFollower::isValid() const {
    return isUsable(content) && isBetween(startAlpha, 0.f, 1.f) && isBetween(endAlpha, 0.f, 1.f) &&
            isBetween(alphaStart, 0.f, 1.f) && isBetween(alphaEnd, alphaStart, 1.f) &&
            isBetween(alphaExponent, 0.01f, 100.f) && isBetween(startRadius, 0.f, kMaxLength) &&
            isBetween(endRadius, 0.f, kMaxLength);
}

WindowAnimation::WindowAnimation(const WindowAnimationSpec& spec)
      : mTracking(spec.tracking),
        mStart(spec.start),
        mTarget(spec.target),
        mX(spec.springX, centerX(spec.start), spec.velocityX, centerX(spec.target), kRestPixels),
        mY(spec.springY, trackedY(spec.start), spec.velocityY, trackedY(spec.target), kRestPixels),
        mSize(spec.springSize, 0., spec.velocitySize, 1., restSize(spec.start, spec.target)),
        mLastTimeNs(spec.startTimeNs) {}

float WindowAnimation::trackedY(const FloatRect& r) const {
    switch (mTracking) {
        case WindowAnimationSpec::Tracking::Top:
            return r.top;
        case WindowAnimationSpec::Tracking::Center:
            return (r.top + r.bottom) / 2.f;
        case WindowAnimationSpec::Tracking::Bottom:
            return r.bottom;
    }
}

void WindowAnimation::advanceTo(int64_t presentTimeNs) {
    if (mFinished) return;
    if (!mSeen && mLastTimeNs &&
        (*mLastTimeNs < presentTimeNs - kMaxStartBeforeNs ||
         *mLastTimeNs > presentTimeNs + kMaxStartAfterNs)) {
        mLastTimeNs.reset();
    }
    mSeen = true;
    if (!mLastTimeNs) {
        mLastTimeNs = presentTimeNs;
        return;
    }
    // The prediction of a present time can move back a little.
    if (presentTimeNs <= *mLastTimeNs) return;

    const int64_t stepNs = std::min(presentTimeNs - *mLastTimeNs, kMaxStepNs);
    mLastTimeNs = presentTimeNs;
    mElapsedNs += stepNs;

    const double seconds = static_cast<double>(stepNs) / 1e9;
    mX.advance(seconds);
    mY.advance(seconds);
    mSize.advance(seconds);
    // The window must not get smaller than its target, which can be an icon.
    if (mSize.value() >= 1.) mSize.finish();
    mLook = std::max(mLook, progress());

    if ((mX.isAtRest() && mY.isAtRest() && mSize.isAtRest()) || mElapsedNs >= kMaxDurationNs) {
        mX.finish();
        mY.finish();
        mSize.finish();
        mLook = 1.f;
        mFinished = true;
    }
}

bool WindowAnimation::retarget(const FloatRect& target) {
    if (!isUsable(target)) return false;

    const FloatRect current = currentRect();
    const double progress = std::max(mSize.value(), kMinProgress);
    if (haveSameSize(target, mTarget)) {
        // Only the place changes, for example every frame because the target moves itself. The size
        // goes on as before.
    } else if (progress < kSizeArrived) {
        // Choose a start size that gives the current size at the current progress.
        const auto startLength = [&](double now, double end) {
            return static_cast<float>((now - end * progress) / (1. - progress));
        };
        mStart = FloatRect(0.f, 0.f, startLength(current.getWidth(), target.getWidth()),
                           startLength(current.getHeight(), target.getHeight()));
    } else {
        mStart = FloatRect(0.f, 0.f, current.getWidth(), current.getHeight());
        mSize.restartAt(0.);
    }
    mTarget = target;
    mSize.setRestDistance(restSize(mStart, mTarget));
    mX.setTarget(centerX(target));
    mY.setTarget(trackedY(target));
    mElapsedNs = 0;
    mFinished = false;
    return true;
}

FloatRect WindowAnimation::currentRect() const {
    const double progress = std::max(mSize.value(), kMinProgress);
    const double width = std::max(lerp(mStart.getWidth(), mTarget.getWidth(), progress), 1.);
    const double height = std::max(lerp(mStart.getHeight(), mTarget.getHeight(), progress), 1.);
    const double left = mX.value() - width / 2.;
    double top = mY.value();
    switch (mTracking) {
        case WindowAnimationSpec::Tracking::Top:
            break;
        case WindowAnimationSpec::Tracking::Center:
            top -= height / 2.;
            break;
        case WindowAnimationSpec::Tracking::Bottom:
            top -= height;
            break;
    }
    return FloatRect(static_cast<float>(left), static_cast<float>(top),
                     static_cast<float>(left + width), static_cast<float>(top + height));
}

WindowAnimation::State WindowAnimation::getState() const {
    return {.rect = currentRect(),
            .progress = progress(),
            .velocityX = static_cast<float>(mX.velocity()),
            .velocityY = static_cast<float>(mY.velocity()),
            .velocitySize = static_cast<float>(mSize.velocity())};
}

WindowFollowerState WindowAnimation::apply(const WindowFollower& follower) const {
    const FloatRect rect = currentRect();
    WindowFollowerState state{.layerId = follower.layerId, .crop = follower.content};

    const float contentWidth = follower.content.getWidth();
    const float contentHeight = follower.content.getHeight();
    if (follower.fit == WindowFollower::Fit::Fill) {
        state.scaleX = rect.getWidth() / contentWidth;
        state.scaleY = rect.getHeight() / contentHeight;
    } else {
        // Fit the short side and crop the long one, but never enlarge the content.
        const bool portrait = contentHeight > contentWidth;
        const float scale = std::min(portrait ? rect.getWidth() / contentWidth
                                              : rect.getHeight() / contentHeight,
                                     1.f);
        const bool center = follower.fit == WindowFollower::Fit::CropCenter;
        state.scaleX = state.scaleY = scale;
        if (portrait) {
            const float height = rect.getHeight() / scale;
            if (center) state.crop.top += (contentHeight - height) / 2.f;
            state.crop.bottom = state.crop.top + height;
        } else {
            const float width = rect.getWidth() / scale;
            if (center) state.crop.left += (contentWidth - width) / 2.f;
            state.crop.right = state.crop.left + width;
        }
    }
    state.x = rect.left - state.crop.left * state.scaleX;
    state.y = rect.top - state.crop.top * state.scaleY;

    const float range = follower.alphaEnd - follower.alphaStart;
    const float alphaProgress = range > 0.f
            ? std::clamp((mLook - follower.alphaStart) / range, 0.f, 1.f)
            : (mLook >= follower.alphaEnd ? 1.f : 0.f);
    state.alpha =
            std::clamp(static_cast<float>(lerp(follower.startAlpha, follower.endAlpha,
                                               std::pow(alphaProgress, follower.alphaExponent))),
                       0.f, 1.f);

    const float radius =
            std::max(0.f,
                     static_cast<float>(lerp(follower.startRadius, follower.endRadius, mLook)));
    state.cornerRadius =
            follower.scaleRadius ? radius : radius / std::min(state.scaleX, state.scaleY);
    return state;
}

} // namespace android::surfaceflinger::frontend
