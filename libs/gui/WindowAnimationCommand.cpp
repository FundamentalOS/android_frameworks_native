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

#define LOG_TAG "WindowAnimationCommand"

#include <gui/WindowAnimationCommand.h>
#include <private/gui/ParcelUtils.h>

namespace android::gui {

status_t WindowAnimationCommand::writeToParcel(Parcel* parcel) const {
    SAFE_PARCEL(parcel->writeInt32, static_cast<int32_t>(type));
    SAFE_PARCEL(parcel->writeStrongBinder, token);
    switch (type) {
        case Type::Start:
            SAFE_PARCEL(parcel->writeParcelable, animation);
            SAFE_PARCEL(parcel->writeStrongBinder, IInterface::asBinder(listener));
            break;
        case Type::Retarget:
            SAFE_PARCEL(parcel->writeParcelable, target);
            break;
        case Type::Cancel:
            break;
    }
    return NO_ERROR;
}

status_t WindowAnimationCommand::readFromParcel(const Parcel* parcel) {
    int32_t rawType;
    SAFE_PARCEL(parcel->readInt32, &rawType);
    SAFE_PARCEL(parcel->readStrongBinder, &token);
    type = static_cast<Type>(rawType);
    switch (type) {
        case Type::Start: {
            SAFE_PARCEL(parcel->readParcelable, &animation);
            sp<IBinder> binder;
            SAFE_PARCEL(parcel->readNullableStrongBinder, &binder);
            listener = interface_cast<IWindowAnimationListener>(binder);
            return NO_ERROR;
        }
        case Type::Retarget:
            SAFE_PARCEL(parcel->readParcelable, &target);
            return NO_ERROR;
        case Type::Cancel:
            return NO_ERROR;
    }
    ALOGE("Unknown type of window animation command: %d", rawType);
    return BAD_VALUE;
}

} // namespace android::gui
