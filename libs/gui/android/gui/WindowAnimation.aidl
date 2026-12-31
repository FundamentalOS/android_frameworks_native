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

package android.gui;

/**
 * Moves layers with springs from one rectangle to another. SurfaceFlinger runs the animation, so
 * that every frame shows them where they should be at the time the frame is on the screen, even if
 * the process that started it is busy.
 *
 * While it runs, it sets the position, matrix, crop, alpha and corner radius of its layers, and what
 * other transactions say about these has no effect. When it ends, the layers keep the last values.
 *
 * It ends when the springs are at rest, or five seconds after the last time it got a target. There can
 * be up to 16 followers in an animation, and up to 32 animations at a time.
 *
 * @hide
 */
parcelable WindowAnimation {
    parcelable Bounds {
        float left;
        float top;
        float right;
        float bottom;
    }

    parcelable Spring {
        // For a mass of one, in 1/s^2.
        float stiffness;
        // One is critical damping.
        float dampingRatio = 1.0f;
    }

    /** What the vertical spring moves. The rectangle grows away from it. */
    @Backing(type="int")
    enum Tracking {
        TOP,
        CENTER,
        BOTTOM,
    }

    @Backing(type="int")
    enum Fit {
        /**
         * Keep the proportions, and crop the bottom or the right of what does not fit. The content
         * is never enlarged, so it does not fill a rectangle that is larger.
         */
        CROP,
        /** Like CROP, but crop the same from both sides. */
        CROP_CENTER,
        /** Stretch the content. */
        FILL,
    }

    /** How a layer is drawn into the rectangle. */
    parcelable Follower {
        /** The handle of the layer. In Java, it is set from the SurfaceControl. */
        @nullable IBinder layer;

        /** The part of the layer that fills the rectangle, in the coordinates of the layer. */
        Bounds content;
        Fit fit = Fit.CROP;

        /**
         * The alpha changes while the progress of the size goes from alphaStart to alphaEnd, both
         * between 0 and 1. An exponent above one begins slowly.
         */
        float startAlpha = 1.0f;
        float endAlpha = 1.0f;
        float alphaStart = 0.0f;
        float alphaEnd = 1.0f;
        float alphaExponent = 1.0f;

        /** The corner radius as it looks on the screen. */
        float startRadius = 0.0f;
        float endRadius = 0.0f;
        /** If set, the radius is in the coordinates of the layer, and is scaled with it. */
        boolean scaleRadius = false;
    }

    /**
     * Where an animation is. A new one can continue from the bounds and the first two velocities,
     * but its progress begins at zero, and the alpha and radius with it. To keep these going, use
     * retargetWindowAnimation instead.
     */
    parcelable State {
        Bounds bounds;
        /** Of the size. */
        float progress = 0.0f;
        float velocityX = 0.0f;
        float velocityY = 0.0f;
        float velocitySize = 0.0f;
    }

    /** Both are in the coordinates of the parent of the layers. */
    Bounds start;
    Bounds target;
    Tracking tracking = Tracking.CENTER;

    Spring springX;
    Spring springY;
    Spring springSize;

    /** In pixels per second. */
    float velocityX = 0.0f;
    float velocityY = 0.0f;
    /** The share of the whole change of size per second. */
    float velocitySize = 0.0f;

    /**
     * When the start rectangle was on the screen, in System.nanoTime(). The first frame continues
     * from there. If it is zero, or can not be right, the first frame shows the start rectangle.
     */
    long startTimeNanos = 0;

    Follower[] followers = {};
}
