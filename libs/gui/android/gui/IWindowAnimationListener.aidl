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

package android.gui;

import android.gui.WindowAnimation;

/** @hide */
@RequiresNoPermission
oneway interface IWindowAnimationListener {
    @Backing(type="int")
    enum EndReason {
        /** The frame that shows the layers at the target is being composed. */
        ARRIVED,
        /** It was canceled. */
        CANCELED,
        /** All its layers, or its token, are used by a newer animation. */
        REPLACED,
        /** All its layers were destroyed, maybe before it started. */
        LAYERS_GONE,
        /**
         * It did not start, because something in it is not valid or there are too many. If its token
         * was in use, the older animation continues.
         */
        REJECTED,
    }

    /**
     * Called exactly once for each animation that a process with the permission to do so starts.
     * SurfaceFlinger forgets the animations if it restarts.
     *
     * @param state where the layers were left. Is empty for REJECTED.
     */
    void onWindowAnimationEnd(EndReason reason, in WindowAnimation.State state);
}
