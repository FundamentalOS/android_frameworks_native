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

#include <vector>

#include <android/gui/BnWindowAnimationListener.h>
#include <binder/Binder.h>
#include <gtest/gtest.h>

#include "FrontEnd/WindowAnimationHandler.h"

namespace android::surfaceflinger::frontend {
namespace {

using gui::IWindowAnimationListener;
using Type = ResolvedWindowAnimationCommand::Type;
using EndReason = IWindowAnimationListener::EndReason;

constexpr int64_t kFrame = 8'333'333;
constexpr int64_t kNow = 1'000'000'000'000;

struct Listener : public gui::BnWindowAnimationListener {
    binder::Status onWindowAnimationEnd(EndReason, const gui::WindowAnimation::State&) override {
        return binder::Status::ok();
    }
};

gui::WindowAnimation::Bounds bounds(float left, float top, float right, float bottom) {
    gui::WindowAnimation::Bounds b;
    b.left = left;
    b.top = top;
    b.right = right;
    b.bottom = bottom;
    return b;
}

gui::WindowAnimation::Spring spring(float stiffness, float dampingRatio) {
    gui::WindowAnimation::Spring s;
    s.stiffness = stiffness;
    s.dampingRatio = dampingRatio;
    return s;
}

class WindowAnimationHandlerTest : public testing::Test {
protected:
    gui::WindowAnimationCommand startCommand(const sp<IBinder>& token) {
        gui::WindowAnimationCommand command;
        command.type = Type::Start;
        command.token = token;
        command.listener = mListener;
        command.animation.start = bounds(0.f, 0.f, 960.f, 2142.f);
        command.animation.target = bounds(90.f, 1690.f, 244.f, 1844.f);
        command.animation.springX = spring(450.f, 0.965f);
        command.animation.springY = spring(400.f, 0.95f);
        command.animation.springSize = spring(500.f, 0.99f);
        gui::WindowAnimation::Follower follower;
        follower.layer = mLayer;
        follower.content = bounds(0.f, 0.f, 960.f, 2142.f);
        command.animation.followers.push_back(follower);
        return command;
    }

    void apply(const gui::WindowAnimationCommand& command) {
        mHandler.apply(resolveWindowAnimationCommand(command, [&](const sp<IBinder>& layer) {
            return layer == mLayer ? 7u : UINT32_MAX;
        }));
    }

    void applySimple(Type type, const sp<IBinder>& token, float left = 500.f) {
        gui::WindowAnimationCommand command;
        command.type = type;
        command.token = token;
        command.target = bounds(left, 500.f, left + 100.f, 600.f);
        apply(command);
    }

    void expectCallback(EndReason reason) {
        const auto callbacks = mHandler.takeCallbacks();
        ASSERT_EQ(callbacks.size(), 1u);
        EXPECT_EQ(callbacks[0].reason, reason);
        EXPECT_EQ(callbacks[0].listener, mListener);
    }

    void runToTheEnd() {
        for (int i = 0; i < 700 && mHandler.isRunning(); i++) {
            mLast = mHandler.advanceTo(kNow + i * kFrame);
        }
        ASSERT_FALSE(mHandler.isRunning());
    }

    WindowAnimationHandler mHandler;
    std::vector<WindowFollowerState> mLast;
    const sp<IBinder> mLayer = sp<BBinder>::make();
    const sp<IBinder> mToken = sp<BBinder>::make();
    const sp<IWindowAnimationListener> mListener = sp<Listener>::make();
};

TEST_F(WindowAnimationHandlerTest, tellsWhenItArrives) {
    apply(startCommand(mToken));
    EXPECT_TRUE(mHandler.takeCallbacks().empty());
    runToTheEnd();
    ASSERT_EQ(mLast.size(), 1u);
    EXPECT_EQ(mLast[0].layerId, 7u);
    EXPECT_FLOAT_EQ(mLast[0].x, 90.f);
    EXPECT_FLOAT_EQ(mLast[0].y, 1690.f);
    expectCallback(EndReason::ARRIVED);
    EXPECT_TRUE(mHandler.takeCallbacks().empty());
}

TEST_F(WindowAnimationHandlerTest, resolvesEverything) {
    gui::WindowAnimationCommand command = startCommand(mToken);
    command.animation.tracking = gui::WindowAnimation::Tracking::BOTTOM;
    command.animation.velocityX = 1.f;
    command.animation.velocityY = 2.f;
    command.animation.velocitySize = 3.f;
    gui::WindowAnimation::Follower& f = command.animation.followers[0];
    f.fit = gui::WindowAnimation::Fit::FILL;
    f.startAlpha = 0.1f;
    f.endAlpha = 0.2f;
    f.alphaStart = 0.3f;
    f.alphaEnd = 0.4f;
    f.alphaExponent = 5.f;
    f.startRadius = 6.f;
    f.endRadius = 7.f;
    f.scaleRadius = true;

    const auto getLayerId = [](const sp<IBinder>&) { return 7u; };
    ResolvedWindowAnimationCommand resolved = resolveWindowAnimationCommand(command, getLayerId);
    EXPECT_EQ(resolved.spec.start, FloatRect(0.f, 0.f, 960.f, 2142.f));
    EXPECT_EQ(resolved.spec.target, FloatRect(90.f, 1690.f, 244.f, 1844.f));
    EXPECT_EQ(resolved.spec.tracking, WindowAnimationSpec::Tracking::Bottom);
    EXPECT_FLOAT_EQ(resolved.spec.springX.stiffness, 450.f);
    EXPECT_FLOAT_EQ(resolved.spec.springY.stiffness, 400.f);
    EXPECT_FLOAT_EQ(resolved.spec.springSize.stiffness, 500.f);
    EXPECT_FLOAT_EQ(resolved.spec.springX.dampingRatio, 0.965f);
    EXPECT_FLOAT_EQ(resolved.spec.velocityX, 1.f);
    EXPECT_FLOAT_EQ(resolved.spec.velocityY, 2.f);
    EXPECT_FLOAT_EQ(resolved.spec.velocitySize, 3.f);
    EXPECT_FALSE(resolved.spec.startTimeNs.has_value());
    ASSERT_EQ(resolved.followers.size(), 1u);
    EXPECT_EQ(resolved.followers[0].content, FloatRect(0.f, 0.f, 960.f, 2142.f));
    EXPECT_EQ(resolved.followers[0].fit, WindowFollower::Fit::Fill);
    EXPECT_FLOAT_EQ(resolved.followers[0].startAlpha, 0.1f);
    EXPECT_FLOAT_EQ(resolved.followers[0].endAlpha, 0.2f);
    EXPECT_FLOAT_EQ(resolved.followers[0].alphaStart, 0.3f);
    EXPECT_FLOAT_EQ(resolved.followers[0].alphaEnd, 0.4f);
    EXPECT_FLOAT_EQ(resolved.followers[0].alphaExponent, 5.f);
    EXPECT_FLOAT_EQ(resolved.followers[0].startRadius, 6.f);
    EXPECT_FLOAT_EQ(resolved.followers[0].endRadius, 7.f);
    EXPECT_TRUE(resolved.followers[0].scaleRadius);

    command.animation.startTimeNanos = kNow;
    resolved = resolveWindowAnimationCommand(command, getLayerId);
    EXPECT_EQ(resolved.spec.startTimeNs, kNow);
}

TEST_F(WindowAnimationHandlerTest, onlyTheTokenCanChangeIt) {
    apply(startCommand(mToken));
    const sp<IBinder> other = sp<BBinder>::make();
    applySimple(Type::Cancel, other);
    applySimple(Type::Retarget, mToken);
    applySimple(Type::Retarget, other, 300.f);
    EXPECT_TRUE(mHandler.isRunning());
    runToTheEnd();
    EXPECT_FLOAT_EQ(mLast[0].x, 500.f);
    expectCallback(EndReason::ARRIVED);

    // Too late. It must do no harm.
    applySimple(Type::Retarget, mToken);
    applySimple(Type::Cancel, mToken);
    EXPECT_FALSE(mHandler.isRunning());
    EXPECT_TRUE(mHandler.takeCallbacks().empty());
}

TEST_F(WindowAnimationHandlerTest, tellsWhenItIsCanceled) {
    apply(startCommand(mToken));
    mHandler.advanceTo(kNow);
    applySimple(Type::Cancel, mToken);
    EXPECT_FALSE(mHandler.isRunning());
    const auto callbacks = mHandler.takeCallbacks();
    ASSERT_EQ(callbacks.size(), 1u);
    EXPECT_EQ(callbacks[0].reason, EndReason::CANCELED);
    EXPECT_FLOAT_EQ(callbacks[0].state.bounds.right, 960.f);
}

TEST_F(WindowAnimationHandlerTest, tellsWhenItIsRejected) {
    gui::WindowAnimationCommand command = startCommand(mToken);
    command.animation.springX.stiffness = 0.f;
    apply(command);
    EXPECT_FALSE(mHandler.isRunning());
    expectCallback(EndReason::REJECTED);
}

TEST_F(WindowAnimationHandlerTest, needsAToken) {
    apply(startCommand(nullptr));
    EXPECT_FALSE(mHandler.isRunning());
    expectCallback(EndReason::REJECTED);
}

TEST_F(WindowAnimationHandlerTest, aRejectedStartChangesNothing) {
    apply(startCommand(mToken));
    gui::WindowAnimationCommand command = startCommand(mToken);
    command.animation.springX.stiffness = 0.f;
    apply(command);
    expectCallback(EndReason::REJECTED);
    EXPECT_TRUE(mHandler.isRunning());
    applySimple(Type::Cancel, mToken);
    expectCallback(EndReason::CANCELED);
}

TEST_F(WindowAnimationHandlerTest, theSameTokenReplacesTheAnimation) {
    apply(startCommand(mToken));
    apply(startCommand(mToken));
    expectCallback(EndReason::REPLACED);
    EXPECT_TRUE(mHandler.isRunning());
    applySimple(Type::Cancel, mToken);
    expectCallback(EndReason::CANCELED);
}

TEST_F(WindowAnimationHandlerTest, anotherAnimationTakesTheLayer) {
    apply(startCommand(mToken));
    apply(startCommand(sp<BBinder>::make()));
    expectCallback(EndReason::REPLACED);
    runToTheEnd();
    expectCallback(EndReason::ARRIVED);
}

TEST_F(WindowAnimationHandlerTest, tellsWhenTheLayerIsGone) {
    apply(startCommand(mToken));
    mHandler.onLayerDestroyed(7);
    EXPECT_FALSE(mHandler.isRunning());
    expectCallback(EndReason::LAYERS_GONE);
}

TEST_F(WindowAnimationHandlerTest, worksWithoutAListener) {
    gui::WindowAnimationCommand command = startCommand(mToken);
    command.listener = nullptr;
    apply(command);
    runToTheEnd();
    EXPECT_TRUE(mHandler.takeCallbacks().empty());
}

} // namespace
} // namespace android::surfaceflinger::frontend
