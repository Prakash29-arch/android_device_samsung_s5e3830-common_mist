/*
 * Copyright 2018 The Android Open Source Project
 * Copyright 2025 The LineageOS Project
 * Copyright 2026 Langsdorff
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

// #define LOG_NDEBUG 0
#define LOG_TAG "android.hardware.media.c2-service.exynos"

#include <android-base/logging.h>
#include <binder/ProcessState.h>
#include <codec2/hidl/1.2/ComponentStore.h>
#include <dlfcn.h>
#include <hidl/HidlTransportSupport.h>
#include <minijail.h>
#include <signal.h>

static constexpr char kBaseSeccompPolicyPath[] =
        "/vendor/etc/seccomp_policy/"
        "android.hardware.media.c2-exynos-seccomp_policy";

// Additional seccomp permissions can be added in this file.
// This file does not exist by default.
static constexpr char kExtSeccompPolicyPath[] =
        "/vendor/etc/seccomp_policy/"
        "android.hardware.media.c2-extended-seccomp_policy";

// We want multiple threads to be running so that a blocking operation
// on one codec does not block the other codecs.
// Extra threads may be needed to handle a stacked IPC sequence that
// contains alternating binder and hwbinder calls. (See b/35283480.)
static constexpr int kThreadCount = 8;

int main(int /* argc */, char** /* argv */) {
    using namespace ::android;

    LOG(DEBUG) << "android.hardware.media.c2@1.2-service.exynos starting...";

    // Set up minijail to limit system calls.
    signal(SIGPIPE, SIG_IGN);
    SetUpMinijail(kBaseSeccompPolicyPath, kExtSeccompPolicyPath);

    // Enable vndbinder to allow vendor-to-vendor binder calls.
    ProcessState::initWithDriver("/dev/vndbinder");

    ProcessState::self()->startThreadPool();
    hardware::configureRpcThreadpool(kThreadCount, true /* callerWillJoin */);

    void* handle = dlopen("libExynosC2ComponentStore.so", RTLD_NOW);
    CHECK(handle != nullptr) << "Failed to dlopen libExynosC2ComponentStore.so: " << dlerror();
    using GetStoreFn = std::shared_ptr<C2ComponentStore> (*)();
    auto getStore = reinterpret_cast<GetStoreFn>(
            dlsym(handle, "_ZN7android29GetCodec2ExynosComponentStoreEv"));
    CHECK(getStore != nullptr) << "Failed to dlsym GetCodec2ExynosComponentStore: " << dlerror();

    sp<hardware::media::c2::V1_2::utils::ComponentStore> store =
            new hardware::media::c2::V1_2::utils::ComponentStore(getStore());
    CHECK_EQ(store->registerAsService("default"), OK)
            << "Failed to register Exynos Codec2 store as default";

    hardware::joinRpcThreadpool();
    return 0;
}
