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

#include <algorithm>
#include <cmath>
#include <initializer_list>
#include <limits>
#include <utility>
#include <vector>

#include <gtest/gtest.h>

#include "FrontEnd/LayerAnimator.h"

namespace android::surfaceflinger::frontend {
namespace {

constexpr int64_t kMs = 1'000'000;
constexpr int64_t k120Hz = 8'333'333;
constexpr int64_t kNow = 1'000'000'000'000;
constexpr uint32_t kLayer = 7;

// The values with which the launcher sends a window to its icon.
WindowAnimationSpec homeSpec(uint64_t id = 1) {
    return {.id = id,
            .start = FloatRect(120.f, 300.f, 840.f, 1906.f),
            .target = FloatRect(90.f, 1690.f, 244.f, 1844.f),
            .tracking = WindowAnimationSpec::Tracking::Center,
            .springX = {450.f, 0.965f},
            .springY = {400.f, 0.95f},
            .springSize = {500.f, 0.99f},
            .velocityY = -3000.f};
}

WindowFollower window(uint32_t layerId = kLayer) {
    return {.layerId = layerId,
            .content = FloatRect(0.f, 0.f, 960.f, 2142.f),
            .endAlpha = 0.f,
            .alphaEnd = 0.85f,
            .alphaExponent = 3.f,
            .startRadius = 60.f,
            .endRadius = 77.f};
}

void expectNear(const FloatRect& a, const FloatRect& b, float tolerance) {
    EXPECT_NEAR(a.left, b.left, tolerance);
    EXPECT_NEAR(a.top, b.top, tolerance);
    EXPECT_NEAR(a.right, b.right, tolerance);
    EXPECT_NEAR(a.bottom, b.bottom, tolerance);
}

// Expects that this, and nothing else, ended since the last time.
void expectEnd(LayerAnimator& animator, uint64_t id, LayerAnimator::EndReason reason) {
    const std::vector<LayerAnimator::End> ends = animator.takeEnds();
    ASSERT_EQ(ends.size(), 1u);
    EXPECT_EQ(ends[0].id, id);
    EXPECT_EQ(ends[0].reason, reason);
}

TEST(WindowAnimationTest, firstFrameShowsTheStart) {
    WindowAnimation animation(homeSpec());
    animation.advanceTo(kNow);
    expectNear(animation.getState().rect, homeSpec().start, 0.001f);
    EXPECT_FALSE(animation.isFinished());
}

TEST(WindowAnimationTest, continuesFromTheTimeTheStartWasShown) {
    WindowAnimationSpec spec = homeSpec();
    spec.startTimeNs = kNow;
    WindowAnimation known(spec);
    known.advanceTo(kNow + k120Hz);

    WindowAnimation first(homeSpec());
    first.advanceTo(kNow);
    first.advanceTo(kNow + k120Hz);
    expectNear(known.getState().rect, first.getState().rect, 0.001f);
    EXPECT_LT(known.getState().rect.top, homeSpec().start.top);
}

TEST(WindowAnimationTest, endsExactlyAtTheTarget) {
    for (auto tracking : {WindowAnimationSpec::Tracking::Top, WindowAnimationSpec::Tracking::Center,
                          WindowAnimationSpec::Tracking::Bottom}) {
        WindowAnimationSpec spec = homeSpec();
        spec.tracking = tracking;
        WindowAnimation animation(spec);
        int64_t now = kNow;
        while (!animation.isFinished() && now < kNow + 2'000 * kMs) {
            animation.advanceTo(now += k120Hz);
        }
        EXPECT_TRUE(animation.isFinished());
        expectNear(animation.getState().rect, spec.target, 0.001f);
        EXPECT_EQ(animation.getState().progress, 1.f);
    }
}

TEST(WindowAnimationTest, doesNotJumpAtTheEnd) {
    WindowAnimationSpec closing = homeSpec();
    // The size arrives last.
    closing.springSize = {100.f, 1.f};
    closing.velocityY = 0.f;
    WindowAnimationSpec opening = closing;
    std::swap(opening.start, opening.target);
    for (const WindowAnimationSpec& spec : {closing, opening}) {
        for (bool retarget : {false, true}) {
            WindowAnimation animation(spec);
            FloatRect last;
            int64_t now = kNow;
            while (!animation.isFinished() && now < kNow + 4'000 * kMs) {
                last = animation.getState().rect;
                animation.advanceTo(now += k120Hz);
                if (retarget && now == kNow + 20 * k120Hz) {
                    FloatRect target = spec.target;
                    target.right += 100.f;
                    target.bottom += 100.f;
                    ASSERT_TRUE(animation.retarget(target));
                }
            }
            EXPECT_TRUE(animation.isFinished());
            expectNear(animation.getState().rect, last, 1.f);
        }
    }
}

TEST(WindowAnimationTest, aMissedFrameDoesNotChangeThePath) {
    WindowAnimation all(homeSpec());
    WindowAnimation missed(homeSpec());
    for (int i = 0; i <= 12; i++) {
        all.advanceTo(kNow + i * k120Hz);
        if (i != 5 && i != 6) missed.advanceTo(kNow + i * k120Hz);
    }
    expectNear(all.getState().rect, missed.getState().rect, 0.01f);
}

TEST(WindowAnimationTest, doesNotJumpAfterALongPause) {
    WindowAnimation paused(homeSpec());
    paused.advanceTo(kNow);
    paused.advanceTo(kNow + 10'000 * kMs);
    WindowAnimation expected(homeSpec());
    expected.advanceTo(kNow);
    expected.advanceTo(kNow + 50 * kMs);
    expectNear(paused.getState().rect, expected.getState().rect, 0.01f);
    EXPECT_FALSE(paused.isFinished());
}

TEST(WindowAnimationTest, ignoresATimeInThePast) {
    WindowAnimation animation(homeSpec());
    animation.advanceTo(kNow);
    animation.advanceTo(kNow + k120Hz);
    const FloatRect before = animation.getState().rect;
    animation.advanceTo(kNow + k120Hz - kMs);
    expectNear(animation.getState().rect, before, 0.f);
}

TEST(WindowAnimationTest, neverGetsSmallerThanTheTarget) {
    WindowAnimationSpec spec = homeSpec();
    spec.springSize = {500.f, 0.3f};
    WindowAnimation animation(spec);
    for (int i = 0; i < 200; i++) {
        animation.advanceTo(kNow + i * k120Hz);
        EXPECT_GE(animation.getState().rect.getWidth(), spec.target.getWidth() - 0.001f);
    }
}

TEST(WindowAnimationTest, endsEvenIfItNeverRests) {
    WindowAnimationSpec spec = homeSpec();
    spec.springX = {450.f, 0.01f};
    WindowAnimation animation(spec);
    for (int i = 0; i < 620; i++) animation.advanceTo(kNow + i * k120Hz);
    EXPECT_TRUE(animation.isFinished());
    expectNear(animation.getState().rect, spec.target, 0.001f);
}

TEST(WindowAnimationTest, retargetDoesNotJump) {
    for (auto tracking : {WindowAnimationSpec::Tracking::Top, WindowAnimationSpec::Tracking::Center,
                          WindowAnimationSpec::Tracking::Bottom}) {
        WindowAnimationSpec spec = homeSpec();
        spec.tracking = tracking;
        WindowAnimation animation(spec);
        for (int i = 0; i < 10; i++) animation.advanceTo(kNow + i * k120Hz);
        const WindowAnimation::State before = animation.getState();

        const FloatRect target(600.f, 200.f, 800.f, 420.f);
        animation.retarget(target);
        const WindowAnimation::State after = animation.getState();
        expectNear(after.rect, before.rect, 0.01f);
        EXPECT_EQ(after.velocityX, before.velocityX);
        EXPECT_EQ(after.velocityY, before.velocityY);

        for (int i = 10; i < 300; i++) animation.advanceTo(kNow + i * k120Hz);
        EXPECT_TRUE(animation.isFinished());
        expectNear(animation.getState().rect, target, 0.001f);
    }
}

TEST(WindowAnimationTest, cropKeepsProportions) {
    WindowAnimation animation(homeSpec());
    animation.advanceTo(kNow);
    const WindowFollowerState state = animation.apply(window());
    EXPECT_FLOAT_EQ(state.x, 120.f);
    EXPECT_FLOAT_EQ(state.y, 300.f);
    EXPECT_FLOAT_EQ(state.scaleX, 0.75f);
    EXPECT_FLOAT_EQ(state.scaleY, 0.75f);
    EXPECT_FLOAT_EQ(state.crop.right, 960.f);
    EXPECT_NEAR(state.crop.bottom, 1606.f / 0.75f, 0.01f);
    EXPECT_FLOAT_EQ(state.alpha, 1.f);
    EXPECT_FLOAT_EQ(state.cornerRadius, 80.f);
}

TEST(WindowAnimationTest, fillStretches) {
    WindowFollower follower = window();
    follower.fit = WindowFollower::Fit::Fill;
    WindowAnimation animation(homeSpec());
    animation.advanceTo(kNow);
    const WindowFollowerState state = animation.apply(follower);
    EXPECT_FLOAT_EQ(state.scaleX, 720.f / 960.f);
    EXPECT_FLOAT_EQ(state.scaleY, 1606.f / 2142.f);
    EXPECT_FLOAT_EQ(state.crop.bottom, 2142.f);
}

TEST(WindowAnimationTest, theContentCanBeAPartOfTheLayer) {
    WindowFollower follower = window();
    follower.content = FloatRect(100.f, 200.f, 1060.f, 2342.f);
    WindowAnimation animation(homeSpec());
    animation.advanceTo(kNow);
    for (auto fit : {WindowFollower::Fit::Crop, WindowFollower::Fit::Fill}) {
        follower.fit = fit;
        const WindowFollowerState state = animation.apply(follower);
        // The corner of the content is at the corner of the rectangle.
        EXPECT_FLOAT_EQ(state.crop.left, 100.f);
        EXPECT_FLOAT_EQ(state.crop.top, 200.f);
        EXPECT_NEAR(state.x + 100.f * state.scaleX, 120.f, 0.01f);
        EXPECT_NEAR(state.y + 200.f * state.scaleY, 300.f, 0.01f);
    }
}

TEST(WindowAnimationTest, cropCenterCropsBothSides) {
    WindowFollower follower = window();
    follower.fit = WindowFollower::Fit::CropCenter;
    WindowAnimationSpec spec = homeSpec();
    spec.start = FloatRect(0.f, 100.f, 480.f, 600.f);
    WindowAnimation animation(spec);
    animation.advanceTo(kNow);
    const WindowFollowerState state = animation.apply(follower);
    EXPECT_FLOAT_EQ(state.scaleX, 0.5f);
    EXPECT_NEAR(state.crop.top, 571.f, 0.01f);
    EXPECT_NEAR(state.crop.bottom, 1571.f, 0.01f);
    EXPECT_NEAR(state.y + state.crop.top * state.scaleY, 100.f, 0.01f);
    EXPECT_NEAR(state.y + state.crop.bottom * state.scaleY, 600.f, 0.01f);
}

TEST(WindowAnimationTest, theRadiusCanBeScaledWithTheLayer) {
    WindowFollower follower = window();
    follower.scaleRadius = true;
    WindowAnimation animation(homeSpec());
    animation.advanceTo(kNow);
    EXPECT_FLOAT_EQ(animation.apply(follower).cornerRadius, 60.f);
}

TEST(WindowAnimationTest, alphaReachesItsEndBeforeTheWindowArrives) {
    WindowAnimation animation(homeSpec());
    float last = 1.f;
    for (int i = 0; i < 200; i++) {
        animation.advanceTo(kNow + i * k120Hz);
        const float alpha = animation.apply(window()).alpha;
        EXPECT_LE(alpha, last);
        if (animation.getState().progress >= 0.85f) {
            EXPECT_EQ(alpha, 0.f);
        }
        last = alpha;
    }
    EXPECT_EQ(last, 0.f);
}

TEST(WindowAnimationTest, alphaFollowsTheCurve) {
    WindowAnimation animation(homeSpec());
    animation.advanceTo(kNow);
    for (int i = 1; i < 40; i++) {
        animation.advanceTo(kNow + i * k120Hz);
        const float t = std::min(animation.getState().progress / 0.85f, 1.f);
        EXPECT_NEAR(animation.apply(window()).alpha, 1.f - t * t * t, 0.001f);
    }
}

TEST(WindowAnimationTest, cropsTheWidthOfALandscapeWindow) {
    WindowFollower follower = window();
    follower.content = FloatRect(0.f, 0.f, 2142.f, 960.f);
    WindowAnimationSpec spec = homeSpec();
    spec.start = FloatRect(100.f, 100.f, 1100.f, 580.f);
    WindowAnimation animation(spec);
    animation.advanceTo(kNow);
    const WindowFollowerState state = animation.apply(follower);
    EXPECT_FLOAT_EQ(state.scaleX, 0.5f);
    EXPECT_FLOAT_EQ(state.crop.right, 2000.f);
    EXPECT_FLOAT_EQ(state.crop.bottom, 960.f);
}

TEST(WindowAnimationTest, retargetAfterArrivalStartsFromWhatIsShown) {
    WindowAnimation animation(homeSpec());
    int64_t now = kNow;
    while (!animation.isFinished()) animation.advanceTo(now += k120Hz);
    EXPECT_EQ(animation.apply(window()).alpha, 0.f);

    const FloatRect target(0.f, 0.f, 720.f, 1600.f);
    ASSERT_TRUE(animation.retarget(target));
    EXPECT_FALSE(animation.isFinished());
    expectNear(animation.getState().rect, homeSpec().target, 0.01f);

    float width = animation.getState().rect.getWidth();
    while (!animation.isFinished()) {
        animation.advanceTo(now += k120Hz);
        EXPECT_LT(std::abs(animation.getState().rect.getWidth() - width), 80.f);
        width = animation.getState().rect.getWidth();
        // It has faded out and must not come back.
        EXPECT_EQ(animation.apply(window()).alpha, 0.f);
    }
    expectNear(animation.getState().rect, target, 0.001f);
}

TEST(WindowAnimationTest, retargetGivesItTimeToArrive) {
    WindowAnimationSpec spec = homeSpec();
    spec.springX = {450.f, 0.01f};
    WindowAnimation animation(spec);
    int64_t now = kNow;
    for (int i = 0; i < 590; i++) animation.advanceTo(now += k120Hz);
    ASSERT_FALSE(animation.isFinished());
    ASSERT_TRUE(animation.retarget(FloatRect(0.f, 0.f, 720.f, 1600.f)));
    for (int i = 0; i < 60; i++) animation.advanceTo(now += k120Hz);
    EXPECT_FALSE(animation.isFinished());
}

TEST(WindowAnimationTest, aTargetThatOnlyMovesDoesNotChangeTheSize) {
    WindowAnimation still(homeSpec());
    WindowAnimation moving(homeSpec());
    FloatRect target = homeSpec().target;
    int64_t now = kNow;
    for (int i = 0; i < 200 && !still.isFinished(); i++) {
        still.advanceTo(now);
        moving.advanceTo(now);
        now += k120Hz;
        EXPECT_NEAR(moving.getState().progress, still.getState().progress, 0.001f);
        target = FloatRect(target.left - 0.3f, target.top - 0.3f, target.right - 0.3f,
                           target.bottom - 0.3f);
        ASSERT_TRUE(moving.retarget(target));
    }
    EXPECT_TRUE(still.isFinished());

    // It ends soon after the target stops.
    for (int i = 0; i < 60; i++) moving.advanceTo(now += k120Hz);
    EXPECT_TRUE(moving.isFinished());
    expectNear(moving.getState().rect, target, 0.001f);
}

TEST(WindowAnimationTest, ignoresAStartTimeThatCanNotBe) {
    using Limits = std::numeric_limits<int64_t>;
    for (int64_t startTime : {Limits::min(), int64_t{0}, kNow - 2'000 * kMs, kNow + 60 * kMs,
                              kNow + 2'000 * kMs, Limits::max()}) {
        SCOPED_TRACE(startTime);
        WindowAnimationSpec spec = homeSpec();
        spec.startTimeNs = startTime;
        WindowAnimation animation(spec);
        animation.advanceTo(kNow);
        expectNear(animation.getState().rect, spec.start, 0.001f);
        animation.advanceTo(kNow + k120Hz);
        EXPECT_GT(animation.getState().progress, 0.f);
        for (int i = 2; i < 200; i++) animation.advanceTo(kNow + i * k120Hz);
        EXPECT_TRUE(animation.isFinished());
    }
}

// Whatever is valid must give values that a layer can have, however strange the animation looks.
TEST(WindowAnimationTest, everythingValidGivesUsableValues) {
    uint32_t state = 1;
    const auto pick = [&](std::initializer_list<float> values) {
        state = state * 1664525u + 1013904223u;
        return values.begin()[(state >> 16) % values.size()];
    };
    const auto rect = [&]() {
        const float left = pick({-1e5f, -500.f, 0.f, 99'999.f});
        const float top = pick({-1e5f, 0.f, 1000.f, 99'999.f});
        return FloatRect(left, top, pick({left + 1.f, 1e5f}), pick({top + 1.f, 1e5f}));
    };
    const auto spring = [&]() {
        return SpringParams{pick({1.f, 400.f, 1e5f}), pick({0.01f, 0.9f, 1.f, 100.f})};
    };
    for (int i = 0; i < 5'000; i++) {
        SCOPED_TRACE(i);
        WindowAnimationSpec spec{.start = rect(),
                                 .target = rect(),
                                 .springX = spring(),
                                 .springY = spring(),
                                 .springSize = spring(),
                                 .velocityX = pick({-1e6f, 0.f, 1e6f}),
                                 .velocityY = pick({-1e6f, 0.f, 1e6f}),
                                 .velocitySize = pick({-1e3f, 0.f, 1e3f})};
        WindowFollower follower{.content = rect(),
                                .endAlpha = 0.f,
                                .alphaExponent = pick({0.01f, 3.f, 100.f}),
                                .startRadius = pick({0.f, 1e5f}),
                                .endRadius = pick({0.f, 1e5f})};
        ASSERT_TRUE(spec.isValid());
        ASSERT_TRUE(follower.isValid());
        WindowAnimation animation(spec);
        for (int frame = 0; frame < 30; frame++) {
            if (frame == 15) ASSERT_TRUE(animation.retarget(rect()));
            animation.advanceTo(kNow + frame * k120Hz);
            for (auto fit : {WindowFollower::Fit::Crop, WindowFollower::Fit::CropCenter,
                             WindowFollower::Fit::Fill}) {
                follower.fit = fit;
                const WindowFollowerState s = animation.apply(follower);
                ASSERT_TRUE(std::isfinite(s.x) && std::isfinite(s.y));
                ASSERT_TRUE(std::isfinite(s.cornerRadius) && s.cornerRadius >= 0.f);
                ASSERT_TRUE(std::isfinite(s.crop.right) && std::isfinite(s.crop.bottom));
                ASSERT_FALSE(s.crop.isEmpty());
                ASSERT_GE(s.scaleX, 1e-6f);
                ASSERT_GE(s.scaleY, 1e-6f);
                ASSERT_TRUE(s.alpha >= 0.f && s.alpha <= 1.f);
            }
        }
    }
}

TEST(LayerAnimatorTest, runsUntilTheAnimationEnds) {
    LayerAnimator animator;
    EXPECT_FALSE(animator.isRunning());
    ASSERT_TRUE(animator.start(homeSpec(), {window(1), window(2)}));

    int frames = 0;
    std::vector<WindowFollowerState> layers;
    while (animator.isRunning() && frames < 300) {
        EXPECT_TRUE(animator.takeEnds().empty());
        layers = animator.advanceTo(kNow + frames++ * k120Hz);
        ASSERT_EQ(layers.size(), 2u);
    }
    EXPECT_FALSE(animator.isRunning());
    expectEnd(animator, 1, LayerAnimator::EndReason::Arrived);
    EXPECT_FLOAT_EQ(layers[0].x, homeSpec().target.left);
    EXPECT_FLOAT_EQ(layers[0].y, homeSpec().target.top);
    EXPECT_TRUE(animator.advanceTo(kNow + 400 * k120Hz).empty());
    EXPECT_TRUE(animator.takeEnds().empty());
}

TEST(LayerAnimatorTest, rejectsWhatIsNotValid) {
    LayerAnimator animator;
    WindowAnimationSpec spec = homeSpec();
    spec.velocityX = std::numeric_limits<float>::quiet_NaN();
    EXPECT_FALSE(animator.start(spec, {window()}));
    spec = homeSpec();
    spec.springY.stiffness = 0.f;
    EXPECT_FALSE(animator.start(spec, {window()}));
    spec = homeSpec();
    spec.target = FloatRect();
    EXPECT_FALSE(animator.start(spec, {window()}));
    WindowFollower follower = window();
    follower.content.right = 0.f;
    EXPECT_FALSE(animator.start(homeSpec(), {follower}));
    follower = window();
    follower.alphaStart = 0.9f;
    EXPECT_FALSE(animator.start(homeSpec(), {follower}));
    spec = homeSpec();
    spec.start.right = std::numeric_limits<float>::max();
    EXPECT_FALSE(animator.start(spec, {window()}));
    EXPECT_FALSE(animator.start(homeSpec(), {}));
    EXPECT_FALSE(animator.start(homeSpec(), {window(1), window(1)}));
    EXPECT_FALSE(animator.isRunning());
    EXPECT_TRUE(animator.takeEnds().empty());
}

TEST(LayerAnimatorTest, aLayerFollowsOnlyTheNewestAnimation) {
    LayerAnimator animator;
    WindowAnimationSpec other = homeSpec(2);
    other.start = FloatRect(5.f, 6.f, 105.f, 206.f);
    ASSERT_TRUE(animator.start(homeSpec(1), {window(1), window(2)}));
    ASSERT_TRUE(animator.start(other, {window(2)}));

    const std::vector<WindowFollowerState> layers = animator.advanceTo(kNow);
    ASSERT_EQ(layers.size(), 2u);
    EXPECT_EQ(layers[0].layerId, 1u);
    EXPECT_FLOAT_EQ(layers[0].x, homeSpec().start.left);
    EXPECT_EQ(layers[1].layerId, 2u);
    EXPECT_FLOAT_EQ(layers[1].x, 5.f);
    EXPECT_TRUE(animator.takeEnds().empty());

    // Nothing follows the first animation any more.
    ASSERT_TRUE(animator.start(homeSpec(3), {window(1)}));
    expectEnd(animator, 1, LayerAnimator::EndReason::Replaced);
    animator.cancel(1);
    EXPECT_TRUE(animator.takeEnds().empty());
    animator.cancel(2);
    expectEnd(animator, 2, LayerAnimator::EndReason::Canceled);
}

TEST(LayerAnimatorTest, theSameIdReplacesTheAnimation) {
    LayerAnimator animator;
    ASSERT_TRUE(animator.start(homeSpec(1), {window(1)}));
    ASSERT_TRUE(animator.start(homeSpec(1), {window(2)}));
    expectEnd(animator, 1, LayerAnimator::EndReason::Replaced);
    const std::vector<WindowFollowerState> layers = animator.advanceTo(kNow);
    ASSERT_EQ(layers.size(), 1u);
    EXPECT_EQ(layers[0].layerId, 2u);
}

TEST(LayerAnimatorTest, limitsWhatOthersCanAskFor) {
    LayerAnimator animator;
    std::vector<WindowFollower> many;
    for (uint32_t i = 0; i < 17; i++) many.push_back(window(i));
    EXPECT_FALSE(animator.start(homeSpec(), many));

    uint32_t started = 0;
    while (started < 1000 && animator.start(homeSpec(started), {window(started)})) started++;
    EXPECT_EQ(started, 32u);
    EXPECT_EQ(animator.advanceTo(kNow).size(), 32u);
    // Replacing one does not make it more.
    EXPECT_TRUE(animator.start(homeSpec(3), {window(3)}));
    EXPECT_EQ(animator.advanceTo(kNow).size(), 32u);
}

TEST(LayerAnimatorTest, cancelTellsPlaceAndSpeed) {
    LayerAnimator animator;
    WindowAnimationSpec spec = homeSpec();
    ASSERT_TRUE(animator.start(spec, {window()}));
    for (int i = 0; i < 10; i++) animator.advanceTo(kNow + i * k120Hz);
    LayerAnimator undisturbed = animator;

    animator.cancel(1);
    EXPECT_FALSE(animator.isRunning());
    const std::vector<LayerAnimator::End> ends = animator.takeEnds();
    ASSERT_EQ(ends.size(), 1u);
    const WindowAnimation::State& state = ends[0].state;

    // Whoever continues with these values moves the center as if nothing had happened.
    spec.start = state.rect;
    spec.velocityX = state.velocityX;
    spec.velocityY = state.velocityY;
    spec.startTimeNs = kNow + 9 * k120Hz;
    ASSERT_TRUE(animator.start(spec, {window()}));
    for (int i = 10; i < 20; i++) {
        const auto a = animator.advanceTo(kNow + i * k120Hz)[0];
        const auto b = undisturbed.advanceTo(kNow + i * k120Hz)[0];
        // The center, which does not depend on the size.
        EXPECT_NEAR(a.x + 480.f * a.scaleX, b.x + 480.f * b.scaleX, 0.05f);
    }
}

TEST(LayerAnimatorTest, endsWhenItsLayersAreGone) {
    LayerAnimator animator;
    ASSERT_TRUE(animator.start(homeSpec(), {window(1), window(2)}));
    animator.onLayerDestroyed(1);
    EXPECT_TRUE(animator.isRunning());
    EXPECT_TRUE(animator.takeEnds().empty());
    animator.onLayerDestroyed(2);
    EXPECT_FALSE(animator.isRunning());
    expectEnd(animator, 1, LayerAnimator::EndReason::LayersGone);
}

} // namespace
} // namespace android::surfaceflinger::frontend
