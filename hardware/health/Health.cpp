/*
 * Copyright (C) 2021 The Android Open Source Project
 * Copyright (C) 2022 The LineageOS Project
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

#include <android-base/file.h>
#include <android-base/logging.h>
#include <android-base/parseint.h>
#include <android-base/strings.h>
#include <android/binder_interface_utils.h>
#include <health-impl/Health.h>
#include <health/utils.h>

#ifndef CHARGER_FORCE_NO_UI
#define CHARGER_FORCE_NO_UI 0
#endif

#if !CHARGER_FORCE_NO_UI
#include <health-impl/ChargerUtils.h>
#endif

using aidl::android::hardware::health::HalHealthLoop;
using aidl::android::hardware::health::Health;

#if !CHARGER_FORCE_NO_UI
using aidl::android::hardware::health::charger::ChargerCallback;
using aidl::android::hardware::health::charger::ChargerModeMain;
#endif

static constexpr const char* gInstanceName = "default";
static constexpr std::string_view gChargerArg{"--charger"};
static constexpr const char* kHvChargerStatusPath =
        "/sys/class/power_supply/battery/hv_charger_status";

namespace aidl::android::hardware::health {

class SamsungHealth : public Health {
  public:
    using Health::Health;

  protected:
    void UpdateHealthInfo(HealthInfo* health_info) override {
        if (health_info->maxChargingCurrentMicroamps > 0) {
            return;
        }
        if (!health_info->chargerAcOnline && !health_info->chargerUsbOnline &&
            !health_info->chargerWirelessOnline) {
            return;
        }

        std::string content;
        if (!::android::base::ReadFileToString(kHvChargerStatusPath, &content, true)) {
            return;
        }

        int hv_status = 0;
        if (!::android::base::ParseInt(::android::base::Trim(content), &hv_status)) {
            return;
        }

        int32_t voltage_uv = 0;
        int32_t current_ua = 0;
        switch (hv_status) {
            case 1:  // AFC_9V_OR_15W
                voltage_uv = 9000000;
                current_ua = 1670000;
                break;
            case 2:  // AFC_12V_OR_20W
                voltage_uv = 12000000;
                current_ua = 1670000;
                break;
            case 3:  // SFC_25W
                voltage_uv = 9000000;
                current_ua = 2770000;
                break;
            case 4:  // SFC_45W
                voltage_uv = 10000000;
                current_ua = 4500000;
                break;
            default:
                if (health_info->chargerAcOnline) {
                    voltage_uv = 5000000;
                    current_ua = 1550000;
                } else if (health_info->chargerUsbOnline) {
                    voltage_uv = 5000000;
                    current_ua = 500000;
                } else {
                    return;
                }
                break;
        }

        health_info->maxChargingVoltageMicrovolts = voltage_uv;
        health_info->maxChargingCurrentMicroamps = current_ua;
    }
};

}  // namespace aidl::android::hardware::health

#if !CHARGER_FORCE_NO_UI
namespace aidl::android::hardware::health {
class ChargerCallbackImpl : public ChargerCallback {
  public:
    using ChargerCallback::ChargerCallback;
    bool ChargerEnableSuspend() override { return true; }
};
}  // namespace aidl::android::hardware::health
#endif

int main(int argc, char** argv) {
#ifdef __ANDROID_RECOVERY__
    android::base::InitLogging(argv, android::base::KernelLogger);
#endif

    // make a default health service
    auto config = std::make_unique<healthd_config>();
    ::android::hardware::health::InitHealthdConfig(config.get());
    auto binder = ndk::SharedRefBase::make<aidl::android::hardware::health::SamsungHealth>(
            gInstanceName, std::move(config));

    if (argc >= 2 && argv[1] == gChargerArg) {
#if !CHARGER_FORCE_NO_UI
        // If charger shouldn't have UI for your device, simply drop the line below
        // for your service implementation. This corresponds to
        // ro.charger.no_ui=true
        return ChargerModeMain(
                binder,
                std::make_shared<aidl::android::hardware::health::ChargerCallbackImpl>(binder));
#endif

        LOG(INFO) << "Starting charger mode without UI.";
    } else {
        LOG(INFO) << "Starting health HAL.";
    }

    auto hal_health_loop = std::make_shared<HalHealthLoop>(binder, binder);
    return hal_health_loop->StartLoop();
}
