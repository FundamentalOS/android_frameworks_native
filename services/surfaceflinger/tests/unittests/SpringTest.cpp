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

#include <cmath>
#include <initializer_list>

#include <gtest/gtest.h>

#include "FrontEnd/Spring.h"

namespace android::surfaceflinger::frontend {
namespace {

// Solves the spring in tiny steps, without the formulas that are tested.
void simulate(SpringParams p, double& x, double& v, double target, double seconds) {
    constexpr int kSteps = 200'000;
    const double dt = seconds / kSteps;
    const double c = 2. * p.dampingRatio * std::sqrt(p.stiffness);
    for (int i = 0; i < kSteps; i++) {
        const double middleV = v + (-p.stiffness * (x - target) - c * v) * dt / 2.;
        const double middleX = x + v * dt / 2.;
        x += middleV * dt;
        v += (-p.stiffness * (middleX - target) - c * middleV) * dt;
    }
}

TEST(SpringTest, followsTheEquationOfMotion) {
    for (float damping : {0.2f, 0.75f, 0.95f, 0.99995f, 1.f, 1.00005f, 1.5f, 3.f}) {
        SCOPED_TRACE(damping);
        const SpringParams params{400.f, damping};
        Spring spring(params, 100., -2000., 900., 0.75);
        double x = 100., v = -2000.;
        for (int i = 0; i < 4; i++) {
            spring.advance(0.04);
            simulate(params, x, v, 900., 0.04);
            EXPECT_NEAR(spring.value(), x, 0.05);
            EXPECT_NEAR(spring.velocity(), v, 0.5);
        }
    }
}

TEST(SpringTest, pathDoesNotDependOnTheFrameRate) {
    for (float damping : {0.5f, 1.f, 2.f}) {
        SCOPED_TRACE(damping);
        Spring once({400.f, damping}, 0., 500., 1000., 0.75);
        Spring often = once;
        once.advance(0.2);
        for (int i = 0; i < 24; i++) often.advance(0.2 / 24.);
        EXPECT_NEAR(once.value(), often.value(), 1e-6);
        EXPECT_NEAR(once.velocity(), often.velocity(), 1e-6);
    }
}

TEST(SpringTest, isNotAtRestWhileItPassesTheTarget) {
    EXPECT_FALSE(Spring({400.f, 0.5f}, 10., 800., 10., 0.75).isAtRest());
    EXPECT_FALSE(Spring({400.f, 0.5f}, 20., 0., 10., 0.75).isAtRest());
    EXPECT_TRUE(Spring({400.f, 0.5f}, 10.5, 10., 10., 0.75).isAtRest());
}

} // namespace
} // namespace android::surfaceflinger::frontend
