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

#include "../skia/UnchangedBlurCache.h"

#include <SkSurface.h>
#include <android-base/properties.h>
#include <common/FlagManager.h>
#include <gtest/gtest.h>
#include <renderengine/impl/ExternalTexture.h>
#include <renderengine/mock/FakeExternalTexture.h>
#include <ui/Fence.h>
#include <ui/GraphicBuffer.h>

#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "RenderEngineTestUtils.h"

namespace android::renderengine {
namespace {

using namespace std::chrono_literals;
using skia::UnchangedBlurCache;

constexpr uint32_t kLayer = 7;
constexpr uint32_t kRadius = 60;

class UnchangedBlurCacheTest : public ::testing::Test {
protected:
    UnchangedBlurCacheTest() {
        mDisplay.namePlusId = "main";
        mDisplay.physicalDisplay = Rect(0, 0, 100, 200);
        mDisplay.clip = mDisplay.physicalDisplay;

        LayerSettings wallpaper;
        wallpaper.geometry.boundaries = FloatRect(0, 0, 100, 200);
        wallpaper.source.buffer.buffer = mTexture;
        wallpaper.source.buffer.fence = Fence::NO_FENCE;
        wallpaper.source.buffer.frameNumber = 1;
        wallpaper.alpha = 1.f;
        LayerSettings color;
        color.geometry.boundaries = FloatRect(0, 0, 100, 50);
        color.source.solidColor = half3(1.f, 0.f, 0.f);
        color.alpha = 0.5f;
        mBelow = {wallpaper, color};
    }

    UnchangedBlurCache::Entry* prepare(nsecs_t now = 0) {
        return mCache.prepare({.display = mDisplay,
                               .target = mTarget,
                               .maxLayerWhitePoint = mWhitePoint,
                               .layersBelow = mBelow},
                              kLayer, mBlurRect, now);
    }

    // Draws a frame and returns whether the blur of the frame before was used.
    bool drawFrame() {
        auto* entry = prepare();
        const bool reused = entry && entry->find(kRadius);
        if (entry && !reused) {
            entry->add(kRadius, makeImage());
        }
        mCache.endFrame(mDisplay.namePlusId, 0);
        return reused;
    }

    static sk_sp<SkImage> makeImage() {
        return SkSurfaces::Raster(SkImageInfo::MakeN32Premul(4, 4))->makeImageSnapshot();
    }

    const std::shared_ptr<ExternalTexture> mTexture =
            std::make_shared<mock::FakeExternalTexture>(100, 200, 1, HAL_PIXEL_FORMAT_RGBA_8888, 0);
    DisplaySettings mDisplay;
    SkImageInfo mTarget = SkImageInfo::MakeN32Premul(100, 200);
    float mWhitePoint = 100.f;
    SkRect mBlurRect = SkRect::MakeWH(100, 200);
    std::vector<LayerSettings> mBelow;
    UnchangedBlurCache mCache;
};

TEST_F(UnchangedBlurCacheTest, nothingChanged_isReused) {
    EXPECT_FALSE(drawFrame());
    EXPECT_TRUE(drawFrame());
    EXPECT_TRUE(drawFrame());
}

TEST_F(UnchangedBlurCacheTest, otherRadius_isComputed) {
    drawFrame();
    EXPECT_EQ(prepare()->find(kRadius + 1), nullptr);
    EXPECT_NE(prepare()->find(kRadius), nullptr);
}

TEST_F(UnchangedBlurCacheTest, anyChangeBehind_isComputed) {
    const std::vector<std::pair<const char*, std::function<void()>>> changes = {
            {"new frame in the same buffer", [&] { mBelow[0].source.buffer.frameNumber++; }},
            {"other buffer",
             [&] {
                 mBelow[0].source.buffer.buffer =
                         std::make_shared<mock::FakeExternalTexture>(100, 200, 2,
                                                                     HAL_PIXEL_FORMAT_RGBA_8888, 0);
             }},
            {"moved",
             [&] { mBelow[0].geometry.positionTransform = mat4::translate(vec4(1, 0, 0, 1)); }},
            {"corner of the parent", [&] { mBelow[0].geometry.otherCrop = FloatRect(0, 0, 9, 9); }},
            {"alpha", [&] { mBelow[1].alpha = 0.6f; }},
            {"colour", [&] { mBelow[1].source.solidColor = half3(0.f, 1.f, 0.f); }},
            {"border", [&] { mBelow[1].borderSettings.strokeWidth = 3.f; }},
            {"order", [&] { std::swap(mBelow[0], mBelow[1]); }},
            {"layer added", [&] { mBelow.push_back(mBelow[1]); }},
            {"layer removed", [&] { mBelow.pop_back(); }},
            {"brightness", [&] { mDisplay.targetLuminanceNits = 50.f; }},
            {"HDR headroom", [&] { mDisplay.targetHdrSdrRatio = 2.f; }},
            {"white point of a layer above", [&] { mWhitePoint = 200.f; }},
            {"blurred area", [&] { mBlurRect = SkRect::MakeWH(100, 150); }},
            {"target", [&] { mTarget = mTarget.makeWH(200, 100); }},
    };
    drawFrame();
    for (const auto& [name, change] : changes) {
        SCOPED_TRACE(name);
        ASSERT_TRUE(drawFrame());
        change();
        EXPECT_FALSE(drawFrame());
    }
}

TEST_F(UnchangedBlurCacheTest, unidentifiableContent_isNeverReused) {
    const LayerSettings wallpaper = mBelow[0];
    const std::vector<std::pair<const char*, std::function<void()>>> cases = {
            {"drawn in place", [&] { mBelow[0].source.buffer.mayChangeInPlace = true; }},
            {"no frame number and no fence", [&] { mBelow[0].source.buffer.frameNumber = 0; }},
            {"replayed commands", [&] { mBelow[0].renderCommandBufferFrameId = 1; }},
            {"blur that lags behind",
             [&] {
                 mBelow[0].backgroundBlurRadius = 10;
                 mBelow[0].blurThrottlingTargetFps = 30;
             }},
    };
    for (const auto& [name, change] : cases) {
        SCOPED_TRACE(name);
        mBelow[0] = wallpaper;
        change();
        drawFrame();
        EXPECT_FALSE(drawFrame());
    }
}

TEST_F(UnchangedBlurCacheTest, doesNotKeepBuffersAlive) {
    drawFrame();
    // The member, and the layer of this test.
    EXPECT_EQ(mTexture.use_count(), 2);
}

TEST_F(UnchangedBlurCacheTest, frameWithoutBlur_dropsImages) {
    drawFrame();
    mCache.endFrame("main", 0);
    EXPECT_EQ(mCache.size(), 0u);
}

TEST_F(UnchangedBlurCacheTest, animatedRadius_keepsOnlyLastImage) {
    for (uint32_t radius = 1; radius <= 3; radius++) {
        prepare()->add(radius, makeImage());
        mCache.endFrame("main", 0);
    }
    EXPECT_EQ(prepare()->find(1), nullptr);
    EXPECT_EQ(prepare()->find(2), nullptr);
    EXPECT_NE(prepare()->find(3), nullptr);
}

TEST_F(UnchangedBlurCacheTest, otherDisplay_dropsOnlyAbandonedImages) {
    drawFrame();
    mCache.endFrame("other", std::chrono::nanoseconds(500ms).count());
    EXPECT_EQ(mCache.size(), 1u);
    mCache.endFrame("other", std::chrono::nanoseconds(2s).count());
    EXPECT_EQ(mCache.size(), 0u);
}

// Draws with the GPU, and compares with an engine that computes every blur.
class UnchangedBlurDrawingTest
      : public ::testing::TestWithParam<std::shared_ptr<RenderEngineFactory>> {
protected:
    static constexpr uint32_t kWidth = 256;
    static constexpr uint32_t kHeight = 512;
    static constexpr const char* kProperty = "debug.renderengine.reuse_unchanged_blurs";

    // An edge at this height behind a blur with this radius.
    struct Scene {
        float edge;
        int radius;
    };

    struct Result {
        std::vector<std::vector<uint32_t>> frames;
        std::string dump;

        // The number that dumpsys shows after this text.
        int count(const std::string& text) const {
            const size_t position = dump.find(text);
            EXPECT_NE(position, std::string::npos) << text;
            return position == std::string::npos ? -1 : atoi(dump.c_str() + position + text.size());
        }
    };

    void SetUp() override {
        if (FlagManager::getInstance().kawase2_off_critical_path()) {
            GTEST_SKIP() << "Pipelined blurs are never reused";
        }
    }

    // There may be only one engine at a time, so each of them draws all frames.
    static Result drawAll(const std::vector<Scene>& scenes, bool reuse) {
        const std::string before = base::GetProperty(kProperty, "");
        EXPECT_TRUE(base::SetProperty(kProperty, reuse ? "true" : "false"));
        const auto engine =
                GetParam()->createRenderEngine(RenderEngine::BlurAlgorithm::KawaseDualFilterV2);
        // Waits for the thread that creates the engine and reads the property.
        engine->getRenderEngineTid();
        base::SetProperty(kProperty, before);

        Result result;
        for (const Scene& scene : scenes) {
            result.frames.push_back(draw(*engine, scene.edge, scene.radius));
        }
        engine->dump(result.dump);
        return result;
    }

    // Draws with and without reuse, and expects no difference.
    static Result drawAndCompare(const std::vector<Scene>& scenes) {
        const Result expected = drawAll(scenes, false);
        Result actual = drawAll(scenes, true);
        EXPECT_EQ(expected.count("Blurs computed: "), static_cast<int>(scenes.size()));
        for (size_t i = 0; i < scenes.size(); i++) {
            SCOPED_TRACE(testing::Message() << "frame " << i << ", edge " << scenes[i].edge
                                            << ", radius " << scenes[i].radius);
            expectEqual(actual.frames[i], expected.frames[i]);
        }
        // Otherwise the comparison would mean nothing.
        EXPECT_NE(expected.frames.front(), expected.frames.back());
        return actual;
    }

    // Draws an edge behind a blur.
    static std::vector<uint32_t> draw(RenderEngine& engine, float edge, int radius) {
        DisplaySettings display;
        display.namePlusId = "main";
        display.physicalDisplay = Rect(0, 0, kWidth, kHeight);
        display.clip = display.physicalDisplay;
        display.outputDataspace = ui::Dataspace::V0_SRGB;

        LayerSettings background;
        background.geometry.boundaries = FloatRect(0, 0, kWidth, kHeight);
        background.source.solidColor = half3(1.f, 0.9f, 0.7f);
        background.sourceDataspace = ui::Dataspace::V0_SRGB;
        background.alpha = 1.f;
        LayerSettings edgeLayer = background;
        edgeLayer.geometry.boundaries = FloatRect(30, 0, kWidth, edge);
        edgeLayer.source.solidColor = half3(0.f, 0.2f, 1.f);
        LayerSettings blur = background;
        blur.backgroundBlurRadius = radius;
        blur.skipContentDraw = true;
        blur.uniqueLayerId = kLayer;

        const auto buffer = std::make_shared<
                impl::ExternalTexture>(sp<GraphicBuffer>::
                                               make(kWidth, kHeight, HAL_PIXEL_FORMAT_RGBA_8888, 1u,
                                                    static_cast<uint64_t>(
                                                            GRALLOC_USAGE_SW_READ_OFTEN |
                                                            GRALLOC_USAGE_SW_WRITE_OFTEN |
                                                            GRALLOC_USAGE_HW_RENDER |
                                                            GRALLOC_USAGE_HW_TEXTURE),
                                                    "output"),
                                       engine,
                                       impl::ExternalTexture::Usage::READABLE |
                                               impl::ExternalTexture::Usage::WRITEABLE);
        auto result =
                engine.drawLayers(display, {background, edgeLayer, blur}, buffer, base::unique_fd())
                        .get();
        EXPECT_TRUE(result.ok());
        if (!result.ok()) return {};
        result.value()->waitForever("UnchangedBlurDrawingTest");
        engine.cleanupPostRender();

        std::vector<uint32_t> pixels(kWidth * kHeight);
        uint8_t* data = nullptr;
        EXPECT_EQ(buffer->getBuffer()->lock(GRALLOC_USAGE_SW_READ_OFTEN,
                                            reinterpret_cast<void**>(&data)),
                  OK);
        if (data == nullptr) return {};
        for (uint32_t y = 0; y < kHeight; y++) {
            memcpy(&pixels[y * kWidth], data + y * buffer->getBuffer()->getStride() * 4,
                   kWidth * 4);
        }
        buffer->getBuffer()->unlock();
        return pixels;
    }

    static void expectEqual(const std::vector<uint32_t>& actual,
                            const std::vector<uint32_t>& expected) {
        ASSERT_EQ(actual.size(), expected.size());
        size_t different = 0;
        int largest = 0;
        for (size_t i = 0; i < actual.size(); i++) {
            different += actual[i] != expected[i];
            for (int shift = 0; shift < 32; shift += 8) {
                largest = std::max(largest,
                                   std::abs(static_cast<int>(actual[i] >> shift & 0xff) -
                                            static_cast<int>(expected[i] >> shift & 0xff)));
            }
        }
        EXPECT_EQ(different, 0u) << "largest difference " << largest;
    }
};

TEST_P(UnchangedBlurDrawingTest, sameRadius_looksLikeComputedBlur) {
    const Result result = drawAndCompare({{200.f, 40},
                                          {200.f, 40},
                                          {200.f, 40},
                                          {280.f, 40},
                                          {280.f, 40},
                                          {200.f, 40},
                                          {200.f, 40},
                                          {280.f, 40}});
    EXPECT_EQ(result.count("Blurs computed: "), 4);
    EXPECT_EQ(result.count(", reused: "), 4);
}

TEST_P(UnchangedBlurDrawingTest, animatedRadius_looksLikeComputedBlur) {
    // All numbers of steps, up and down, and radii at which the original is mixed in.
    std::vector<Scene> scenes;
    for (const int radius : {1, 5, 9, 12, 17, 25, 40, 77, 120, 60, 30, 14, 3}) {
        scenes.push_back({200.f, radius});
    }
    const int onlyUpscaled = static_cast<int>(scenes.size()) - 1;
    scenes.push_back({280.f, 3});
    scenes.push_back({280.f, 77});

    const Result result = drawAndCompare(scenes);
    EXPECT_EQ(result.count("Blurs computed: "), 2);
    EXPECT_EQ(result.count(", only upscaled: "), onlyUpscaled + 1);
}
INSTANTIATE_TEST_SUITE_P(
        UnchangedBlur, UnchangedBlurDrawingTest,
        ::testing::Values(std::make_shared<RenderEngineFactory>(
                "SkiaVkGraphite", RenderEngine::GraphicsApi::Vk,
                RenderEngine::SkiaBackend::Graphite)),
        [](const ::testing::TestParamInfo<std::shared_ptr<RenderEngineFactory>>& info) {
            return info.param->name();
        });

} // namespace
} // namespace android::renderengine
