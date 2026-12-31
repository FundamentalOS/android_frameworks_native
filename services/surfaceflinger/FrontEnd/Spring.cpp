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

#include "Spring.h"

#include <cmath>

namespace android::surfaceflinger::frontend {

namespace {
// The spring is slow if it needs more than a frame of this length to move by its rest distance.
constexpr double kRestFrameSeconds = 0.016;
// Closer than this to critical damping, the other two solutions divide by almost zero.
constexpr double kCriticalRange = 1e-4;
} // namespace

Spring::Spring(SpringParams params, double value, double velocity, double target,
               double restDistance)
      : mFrequency(std::sqrt(params.stiffness)),
        mDampingRatio(params.dampingRatio),
        mValue(value),
        mVelocity(velocity),
        mTarget(target),
        mRestDistance(restDistance) {}

void Spring::advance(double seconds) {
    if (seconds <= 0.) return;

    const double x = mValue - mTarget;
    const double v = mVelocity;
    const double decay = mDampingRatio * mFrequency;
    double newX, newV;

    if (std::abs(mDampingRatio - 1.) < kCriticalRange) {
        const double b = v + mFrequency * x;
        const double e = std::exp(-mFrequency * seconds);
        newX = (x + b * seconds) * e;
        newV = (b - mFrequency * (x + b * seconds)) * e;
    } else if (mDampingRatio < 1.) {
        const double w = mFrequency * std::sqrt(1. - mDampingRatio * mDampingRatio);
        const double b = (v + decay * x) / w;
        const double e = std::exp(-decay * seconds);
        const double c = std::cos(w * seconds);
        const double s = std::sin(w * seconds);
        newX = e * (x * c + b * s);
        newV = e * ((b * w - decay * x) * c - (x * w + decay * b) * s);
    } else {
        const double w = mFrequency * std::sqrt(mDampingRatio * mDampingRatio - 1.);
        const double slow = -decay + w;
        const double fast = -decay - w;
        const double b = (v - slow * x) / (fast - slow);
        const double a = x - b;
        newX = a * std::exp(slow * seconds) + b * std::exp(fast * seconds);
        newV = a * slow * std::exp(slow * seconds) + b * fast * std::exp(fast * seconds);
    }

    mValue = mTarget + newX;
    mVelocity = newV;
}

void Spring::restartAt(double value) {
    mValue = value;
    mVelocity = 0.;
}

void Spring::finish() {
    mValue = mTarget;
    mVelocity = 0.;
}

bool Spring::isAtRest() const {
    return std::abs(mValue - mTarget) < mRestDistance &&
            std::abs(mVelocity) < mRestDistance / kRestFrameSeconds;
}

} // namespace android::surfaceflinger::frontend
