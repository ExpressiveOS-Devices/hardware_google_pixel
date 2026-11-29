/*
 * SPDX-FileCopyrightText: 2026 The ExpressiveOS Project
 * SPDX-License-Identifier: Apache-2.0
 */

#include "ChargingControl.h"

#include <android-base/file.h>
#include <android-base/logging.h>
#include <android-base/parseint.h>
#include <android-base/strings.h>
#include <cerrno>
#include <cstdio>
#include <cstring>
#include <unistd.h>
#include <vector>

#define LOG_TAG "vendor.expressiveos.health-service.default"

namespace aidl {
namespace vendor {
namespace expressiveos {
namespace health {

#ifdef HEALTH_CHARGING_CONTROL_SUPPORTS_TOGGLE
static const std::vector<ChargingEnabledNode> kChargingEnabledNodes = {
#ifdef HEALTH_CHARGING_CONTROL_CHARGING_PATH
        {HEALTH_CHARGING_CONTROL_CHARGING_PATH,
         HEALTH_CHARGING_CONTROL_CHARGING_ENABLED,
         HEALTH_CHARGING_CONTROL_CHARGING_DISABLED,
         {}},
#else
        {"/sys/class/power_supply/battery/battery_charging_enabled", "1", "0",
         static_cast<int>(ChargingControlSupportedMode::TOGGLE) |
                 static_cast<int>(ChargingControlSupportedMode::BYPASS)},
        {"/sys/class/power_supply/battery/charging_enabled", "1", "0",
         static_cast<int>(ChargingControlSupportedMode::TOGGLE) |
                 static_cast<int>(ChargingControlSupportedMode::BYPASS)},
        {"/sys/class/power_supply/battery/input_suspend", "0", "1",
         static_cast<int>(ChargingControlSupportedMode::TOGGLE)},
#endif
};
#endif

#ifdef HEALTH_CHARGING_CONTROL_SUPPORTS_DEADLINE
static const std::vector<std::string> kChargingDeadlineNodes = {
#ifdef HEALTH_CHARGING_CONTROL_DEADLINE_PATH
        HEALTH_CHARGING_CONTROL_DEADLINE_PATH,
#else
        "/sys/class/power_supply/battery/charge_deadline",
#endif
};
#endif

#ifdef HEALTH_CHARGING_CONTROL_SUPPORTS_LIMIT
static const std::vector<ChargingLimitNode> kChargingLimitNodes = {
#if defined(HEALTH_CHARGING_CONTROL_LIMIT_START_PATH) && \
        defined(HEALTH_CHARGING_CONTROL_LIMIT_STOP_PATH)
        {HEALTH_CHARGING_CONTROL_LIMIT_START_PATH,
         HEALTH_CHARGING_CONTROL_LIMIT_STOP_PATH},
#else
        {"/sys/devices/platform/google,charger/charge_start_level",
         "/sys/devices/platform/google,charger/charge_stop_level"},
#endif
};
#endif

[[maybe_unused]] constexpr int kOpenRetryCount = 10;
[[maybe_unused]] constexpr useconds_t kOpenRetryDelayUs = 100000;

ChargingControl::ChargingControl()
    : mChargingEnabledNode(nullptr), mChargingDeadlineNode(nullptr), mChargingLimitNode(nullptr) {
#ifdef HEALTH_CHARGING_CONTROL_SUPPORTS_TOGGLE
#ifdef HEALTH_CHARGING_CONTROL_CHARGING_PATH
    mChargingEnabledNode = &kChargingEnabledNodes[0];
#else
    for (int retries = 0; retries < kOpenRetryCount && !mChargingEnabledNode; retries++) {
        for (const auto& node : kChargingEnabledNodes) {
            if (access(node.path.c_str(), R_OK | W_OK) == 0) {
                mChargingEnabledNode = &node;
                break;
            }
        }
        if (!mChargingEnabledNode && retries + 1 < kOpenRetryCount) {
            usleep(kOpenRetryDelayUs);
        }
    }
    if (!mChargingEnabledNode) {
        LOG(ERROR) << "Failed to find accessible charging enabled sysfs node after "
                   << kOpenRetryCount << " attempts";
    }
#endif
#endif

#ifdef HEALTH_CHARGING_CONTROL_SUPPORTS_DEADLINE
#ifdef HEALTH_CHARGING_CONTROL_DEADLINE_PATH
    mChargingDeadlineNode = &kChargingDeadlineNodes[0];
#else
    for (int retries = 0; retries < kOpenRetryCount && !mChargingDeadlineNode; retries++) {
        for (const auto& node : kChargingDeadlineNodes) {
            if (access(node.c_str(), R_OK | W_OK) == 0) {
                mChargingDeadlineNode = &node;
                break;
            }
        }
        if (!mChargingDeadlineNode && retries + 1 < kOpenRetryCount) {
            usleep(kOpenRetryDelayUs);
        }
    }
    if (!mChargingDeadlineNode) {
        LOG(ERROR) << "Failed to find accessible charging deadline sysfs node after "
                   << kOpenRetryCount << " attempts";
    }
#endif
#endif

#ifdef HEALTH_CHARGING_CONTROL_SUPPORTS_LIMIT
#if defined(HEALTH_CHARGING_CONTROL_LIMIT_START_PATH) && \
        defined(HEALTH_CHARGING_CONTROL_LIMIT_STOP_PATH)
    mChargingLimitNode = &kChargingLimitNodes[0];
#else
    for (int retries = 0; retries < kOpenRetryCount && !mChargingLimitNode; retries++) {
        for (const auto& node : kChargingLimitNodes) {
            if (access(node.min_path.c_str(), R_OK | W_OK) == 0 &&
                access(node.max_path.c_str(), R_OK | W_OK) == 0) {
                mChargingLimitNode = &node;
                break;
            }
        }
        if (!mChargingLimitNode && retries + 1 < kOpenRetryCount) {
            usleep(kOpenRetryDelayUs);
        }
    }
    if (!mChargingLimitNode) {
        LOG(ERROR) << "Failed to find accessible charging limit sysfs nodes after "
                   << kOpenRetryCount << " attempts";
    }
#endif
#endif
}

#ifdef HEALTH_CHARGING_CONTROL_SUPPORTS_TOGGLE
ndk::ScopedAStatus ChargingControl::getChargingEnabled(bool* _aidl_return) {
    if (mChargingEnabledNode == nullptr) {
        return ndk::ScopedAStatus::fromExceptionCode(EX_UNSUPPORTED_OPERATION);
    }
    std::string content;
    if (!android::base::ReadFileToString(mChargingEnabledNode->path, &content, true)) {
        LOG(ERROR) << "Failed to read current charging enabled value";
        return ndk::ScopedAStatus::fromExceptionCode(EX_UNSUPPORTED_OPERATION);
    }

    content = android::base::Trim(content);

    if (content == mChargingEnabledNode->value_true) {
        *_aidl_return = true;
    } else if (content == mChargingEnabledNode->value_false) {
        *_aidl_return = false;
    } else {
        LOG(ERROR) << "Unknown value " << content;
        return ndk::ScopedAStatus::fromExceptionCode(EX_ILLEGAL_STATE);
    }

    return ndk::ScopedAStatus::ok();
}

ndk::ScopedAStatus ChargingControl::setChargingEnabled(bool enabled) {
    if (mChargingEnabledNode == nullptr) {
        return ndk::ScopedAStatus::fromExceptionCode(EX_UNSUPPORTED_OPERATION);
    }
    const auto& value =
            enabled ? mChargingEnabledNode->value_true : mChargingEnabledNode->value_false;
    if (!android::base::WriteStringToFile(value, mChargingEnabledNode->path, true)) {
        LOG(ERROR) << "Failed to write to charging enable node: " << strerror(errno);
        return ndk::ScopedAStatus::fromExceptionCode(EX_UNSUPPORTED_OPERATION);
    }

    return ndk::ScopedAStatus::ok();
}
#else
ndk::ScopedAStatus ChargingControl::getChargingEnabled(bool* /* _aidl_return */) {
    return ndk::ScopedAStatus::fromExceptionCode(EX_UNSUPPORTED_OPERATION);
}

ndk::ScopedAStatus ChargingControl::setChargingEnabled(bool /* enabled */) {
    return ndk::ScopedAStatus::fromExceptionCode(EX_UNSUPPORTED_OPERATION);
}
#endif

#ifdef HEALTH_CHARGING_CONTROL_SUPPORTS_DEADLINE
ndk::ScopedAStatus ChargingControl::getChargingDeadline(int64_t* _aidl_return) {
    if (mChargingDeadlineNode == nullptr) {
        return ndk::ScopedAStatus::fromExceptionCode(EX_UNSUPPORTED_OPERATION);
    }
    std::string content;
    if (!android::base::ReadFileToString(*mChargingDeadlineNode, &content, true)) {
        LOG(ERROR) << "Failed to read current charging deadline value";
        return ndk::ScopedAStatus::fromExceptionCode(EX_UNSUPPORTED_OPERATION);
    }

    content = android::base::Trim(content);
    int64_t deadline = 0;
    if (!android::base::ParseInt(content, &deadline)) {
        LOG(ERROR) << "Failed to parse charging deadline value: " << content;
        return ndk::ScopedAStatus::fromExceptionCode(EX_ILLEGAL_STATE);
    }
    *_aidl_return = deadline;

    return ndk::ScopedAStatus::ok();
}

ndk::ScopedAStatus ChargingControl::setChargingDeadline(int64_t deadline) {
    if (mChargingDeadlineNode == nullptr) {
        return ndk::ScopedAStatus::fromExceptionCode(EX_UNSUPPORTED_OPERATION);
    }
    std::string content = std::to_string(deadline);
    if (!android::base::WriteStringToFile(content, *mChargingDeadlineNode, true)) {
        LOG(ERROR) << "Failed to write to charging deadline node: " << strerror(errno);
        return ndk::ScopedAStatus::fromExceptionCode(EX_ILLEGAL_STATE);
    }

    return ndk::ScopedAStatus::ok();
}
#else
ndk::ScopedAStatus ChargingControl::getChargingDeadline(int64_t* /* _aidl_return */) {
    return ndk::ScopedAStatus::fromExceptionCode(EX_UNSUPPORTED_OPERATION);
}

ndk::ScopedAStatus ChargingControl::setChargingDeadline(int64_t /* deadline */) {
    return ndk::ScopedAStatus::fromExceptionCode(EX_UNSUPPORTED_OPERATION);
}
#endif

#ifdef HEALTH_CHARGING_CONTROL_SUPPORTS_LIMIT
ndk::ScopedAStatus ChargingControl::getChargingLimit(ChargingLimitInfo* _aidl_return) {
    if (mChargingLimitNode == nullptr) {
        return ndk::ScopedAStatus::fromExceptionCode(EX_UNSUPPORTED_OPERATION);
    }
    std::string content;
    if (!android::base::ReadFileToString(mChargingLimitNode->min_path, &content, true)) {
        LOG(ERROR) << "Failed to read current charging limit min value";
        return ndk::ScopedAStatus::fromExceptionCode(EX_UNSUPPORTED_OPERATION);
    }
    int32_t minLimit = 0;
    if (!android::base::ParseInt(android::base::Trim(content), &minLimit)) {
        LOG(ERROR) << "Failed to parse charging limit min value: " << content;
        return ndk::ScopedAStatus::fromExceptionCode(EX_ILLEGAL_STATE);
    }
    _aidl_return->min = minLimit;

    if (!android::base::ReadFileToString(mChargingLimitNode->max_path, &content, true)) {
        LOG(ERROR) << "Failed to read current charging limit max value";
        return ndk::ScopedAStatus::fromExceptionCode(EX_UNSUPPORTED_OPERATION);
    }
    int32_t maxLimit = 0;
    if (!android::base::ParseInt(android::base::Trim(content), &maxLimit)) {
        LOG(ERROR) << "Failed to parse charging limit max value: " << content;
        return ndk::ScopedAStatus::fromExceptionCode(EX_ILLEGAL_STATE);
    }
    _aidl_return->max = maxLimit;

    return ndk::ScopedAStatus::ok();
}

ndk::ScopedAStatus ChargingControl::setChargingLimit(const ChargingLimitInfo& limit) {
    if (mChargingLimitNode == nullptr) {
        return ndk::ScopedAStatus::fromExceptionCode(EX_UNSUPPORTED_OPERATION);
    }
    if (limit.min < 0 || limit.min >= limit.max || limit.max > 100) {
        LOG(ERROR) << "Invalid charging limit range: min=" << limit.min << ", max=" << limit.max;
        return ndk::ScopedAStatus::fromExceptionCode(EX_ILLEGAL_ARGUMENT);
    }

    ChargingLimitInfo cur{};
    ndk::ScopedAStatus status = getChargingLimit(&cur);
    if (!status.isOk()) {
        return status;
    }

    auto writeMin = [&]() -> ndk::ScopedAStatus {
        if (limit.min == cur.min) {
            return ndk::ScopedAStatus::ok();
        }
        if (!android::base::WriteStringToFile(std::to_string(limit.min),
                                              mChargingLimitNode->min_path, true)) {
            LOG(ERROR) << "Failed to write to charging limit min node: " << strerror(errno);
            return ndk::ScopedAStatus::fromExceptionCode(EX_UNSUPPORTED_OPERATION);
        }
        return ndk::ScopedAStatus::ok();
    };

    auto writeMax = [&]() -> ndk::ScopedAStatus {
        if (limit.max == cur.max) {
            return ndk::ScopedAStatus::ok();
        }
        if (!android::base::WriteStringToFile(std::to_string(limit.max),
                                              mChargingLimitNode->max_path, true)) {
            LOG(ERROR) << "Failed to write to charging limit max node: " << strerror(errno);
            return ndk::ScopedAStatus::fromExceptionCode(EX_UNSUPPORTED_OPERATION);
        }
        return ndk::ScopedAStatus::ok();
    };

    if (limit.min < cur.min) {
        status = writeMin();
        if (!status.isOk()) {
            return status;
        }
        return writeMax();
    }

    status = writeMax();
    if (!status.isOk()) {
        return status;
    }
    return writeMin();
}
#else
ndk::ScopedAStatus ChargingControl::getChargingLimit(ChargingLimitInfo* /* _aidl_return */) {
    return ndk::ScopedAStatus::fromExceptionCode(EX_UNSUPPORTED_OPERATION);
}

ndk::ScopedAStatus ChargingControl::setChargingLimit(const ChargingLimitInfo& /* limit */) {
    return ndk::ScopedAStatus::fromExceptionCode(EX_UNSUPPORTED_OPERATION);
}
#endif

ndk::ScopedAStatus ChargingControl::getSupportedMode(int* _aidl_return) {
    int mode = 0;

#ifdef HEALTH_CHARGING_CONTROL_SUPPORTS_TOGGLE
    if (mChargingEnabledNode != nullptr) {
        mode |= static_cast<int>(ChargingControlSupportedMode::TOGGLE);
#ifdef HEALTH_CHARGING_CONTROL_SUPPORTS_BYPASS
        mode |= static_cast<int>(ChargingControlSupportedMode::BYPASS);
#endif
    }
#endif

#ifdef HEALTH_CHARGING_CONTROL_SUPPORTS_DEADLINE
    if (mChargingDeadlineNode != nullptr) {
        mode |= static_cast<int>(ChargingControlSupportedMode::DEADLINE);
    }
#endif

#ifdef HEALTH_CHARGING_CONTROL_SUPPORTS_LIMIT
    if (mChargingLimitNode != nullptr) {
        mode |= static_cast<int>(ChargingControlSupportedMode::LIMIT);
    }
#endif

#ifdef HEALTH_CHARGING_CONTROL_SUPPORTS_TOGGLE
    if (mChargingEnabledNode != nullptr && mChargingEnabledNode->supported_mode.has_value()) {
        *_aidl_return = *mChargingEnabledNode->supported_mode;
    } else {
        *_aidl_return = mode;
    }
#else
    *_aidl_return = mode;
#endif

    return ndk::ScopedAStatus::ok();
}

binder_status_t ChargingControl::dump(int fd, const char** /* args */, uint32_t /* numArgs */) {
    int supportedMode = 0;
    getSupportedMode(&supportedMode);

#ifdef HEALTH_CHARGING_CONTROL_SUPPORTS_TOGGLE
    if (mChargingEnabledNode != nullptr) {
        bool isChargingEnabled = false;
        getChargingEnabled(&isChargingEnabled);
        dprintf(fd, "Charging control node selected: %s\n", mChargingEnabledNode->path.c_str());
        dprintf(fd, "Charging enabled: %s\n", isChargingEnabled ? "true" : "false");
    } else {
        dprintf(fd, "Charging control node selected: (none)\n");
    }
#endif

#ifdef HEALTH_CHARGING_CONTROL_SUPPORTS_DEADLINE
    dprintf(fd, "Charging deadline node selected: %s\n",
            mChargingDeadlineNode != nullptr ? mChargingDeadlineNode->c_str() : "(none)");
#endif

#ifdef HEALTH_CHARGING_CONTROL_SUPPORTS_LIMIT
    if (mChargingLimitNode != nullptr) {
        dprintf(fd, "Charging limit node selected: %s %s\n", mChargingLimitNode->min_path.c_str(),
                mChargingLimitNode->max_path.c_str());
    } else {
        dprintf(fd, "Charging limit node selected: (none)\n");
    }
#endif

    dprintf(fd, "Charging control supported mode: %d\n", supportedMode);

    return STATUS_OK;
}

}  // namespace health
}  // namespace expressiveos
}  // namespace vendor
}  // namespace aidl
