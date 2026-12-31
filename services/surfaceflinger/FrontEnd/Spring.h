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

#pragma once

namespace android::surfaceflinger::frontend {

struct SpringParams {
    float stiffness = 0.f;    // 1/s^2, for a mass of one
    float dampingRatio = 1.f; // 1 is critical damping
};

// A damped spring that is solved exactly, so that its path does not depend on how often it is
// advanced. SpringForce in the framework follows the same path, but only in whole milliseconds.
class Spring {
public:
    Spring() = default;
    // The spring is at rest once it is within restDistance of its target and slow.
    Spring(SpringParams params, double value, double velocity, double target, double restDistance);

    void advance(double seconds);
    void setTarget(double target) { mTarget = target; }
    void setRestDistance(double restDistance) { mRestDistance = restDistance; }
    // Moves the spring somewhere else and stops it there. Its target stays.
    void restartAt(double value);
    // Stops the spring at its target.
    void finish();

    bool isAtRest() const;
    double value() const { return mValue; }
    double velocity() const { return mVelocity; }
    double target() const { return mTarget; }

private:
    double mFrequency = 1.;
    double mDampingRatio = 1.;
    double mValue = 0.;
    double mVelocity = 0.; // per second
    double mTarget = 0.;
    double mRestDistance = 0.;
};

} // namespace android::surfaceflinger::frontend
