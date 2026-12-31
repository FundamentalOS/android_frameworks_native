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
#include <functional>
#include <vector>

#include <android/gui/IWindowAnimationListener.h>
#include <binder/IBinder.h>
#include <gui/WindowAnimationCommand.h>
#include <ui/FloatRect.h>

#include "LayerAnimator.h"

namespace android::surfaceflinger::frontend {

// A WindowAnimationCommand after its layer handles were resolved.
struct ResolvedWindowAnimationCommand {
    using Type = gui::WindowAnimationCommand::Type;

    Type type = Type::Cancel;
    sp<IBinder> token;
    WindowAnimationSpec spec; // its id is set later
    std::vector<WindowFollower> followers;
    sp<gui::IWindowAnimationListener> listener;
    FloatRect target;
};

// Can be called from any thread. Values that an animation can not have are found later, when it is
// started.
ResolvedWindowAnimationCommand resolveWindowAnimationCommand(
        const gui::WindowAnimationCommand&,
        const std::function<uint32_t(const sp<IBinder>&)>& getLayerId);

// Connects the animations with the processes that ask for them. It must be used from the main
// thread.
class WindowAnimationHandler {
public:
    struct Callback {
        sp<gui::IWindowAnimationListener> listener;
        gui::IWindowAnimationListener::EndReason reason;
        gui::WindowAnimation::State state;
    };

    void apply(ResolvedWindowAnimationCommand&&);
    void onLayerDestroyed(uint32_t layerId) { mAnimator.onLayerDestroyed(layerId); }

    // While this is true, a frame is needed at every refresh.
    bool isRunning() const { return mAnimator.isRunning(); }
    std::vector<WindowFollowerState> advanceTo(int64_t presentTimeNs) {
        return mAnimator.advanceTo(presentTimeNs);
    }

    // What has to be sent since the last call. Sending is up to the caller, because it should not
    // happen on the main thread.
    std::vector<Callback> takeCallbacks();

private:
    struct Client {
        uint64_t id;
        sp<IBinder> token;
        sp<gui::IWindowAnimationListener> listener;
    };

    void start(ResolvedWindowAnimationCommand&&);
    void collectEnds();

    LayerAnimator mAnimator;
    uint64_t mLastId = 0;
    std::vector<Client> mClients; // of the running animations
    std::vector<Callback> mCallbacks;
};

} // namespace android::surfaceflinger::frontend
