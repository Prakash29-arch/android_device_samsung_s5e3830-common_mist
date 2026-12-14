//
// SPDX-FileCopyrightText: 2026 Langsdorff
// SPDX-License-Identifier: Apache-2.0
//

#define LOG_TAG "CameraProviderShim"

#include <aidl/android/hardware/camera/common/VendorTagSection.h>
#include <aidl/android/hardware/camera/device/BnCameraDevice.h>
#include <aidl/android/hardware/camera/device/BnCameraDeviceSession.h>
#include <aidl/android/hardware/camera/device/StreamConfigurationMode.h>
#include <aidl/android/hardware/camera/device/StreamType.h>
#include <aidl/android/hardware/camera/provider/BnCameraProvider.h>
#include <android/binder_ibinder.h>
#include <android/binder_manager.h>
#include <android/binder_parcel.h>
#include <android/binder_parcel_utils.h>
#include <dlfcn.h>
#include <fmq/AidlMessageQueue.h>
#include <log/log.h>
#include <system/camera_metadata.h>
#include <unistd.h>

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

namespace {

using ::aidl::android::hardware::camera::common::CameraResourceCost;
using ::aidl::android::hardware::camera::common::VendorTagSection;
using ::aidl::android::hardware::camera::device::BnCameraDevice;
using ::aidl::android::hardware::camera::device::BnCameraDeviceSession;
using ::aidl::android::hardware::camera::device::BufferCache;
using ::aidl::android::hardware::camera::device::CameraMetadata;
using ::aidl::android::hardware::camera::device::CameraOfflineSessionInfo;
using ::aidl::android::hardware::camera::device::CaptureRequest;
using ::aidl::android::hardware::camera::device::ConfigureStreamsRet;
using ::aidl::android::hardware::camera::device::HalStream;
using ::aidl::android::hardware::camera::device::ICameraDevice;
using ::aidl::android::hardware::camera::device::ICameraDeviceCallback;
using ::aidl::android::hardware::camera::device::ICameraDeviceSession;
using ::aidl::android::hardware::camera::device::ICameraInjectionSession;
using ::aidl::android::hardware::camera::device::ICameraOfflineSession;
using ::aidl::android::hardware::camera::device::RequestTemplate;
using ::aidl::android::hardware::camera::device::Stream;
using ::aidl::android::hardware::camera::device::StreamBuffer;
using ::aidl::android::hardware::camera::device::StreamConfiguration;
using ::aidl::android::hardware::camera::device::StreamConfigurationMode;
using ::aidl::android::hardware::camera::device::StreamType;
using ::aidl::android::hardware::camera::provider::BnCameraProvider;
using ::aidl::android::hardware::camera::provider::CameraIdAndStreamCombination;
using ::aidl::android::hardware::camera::provider::ConcurrentCameraIdCombination;
using ::aidl::android::hardware::camera::provider::ICameraProvider;
using ::aidl::android::hardware::camera::provider::ICameraProviderCallback;
using ::aidl::android::hardware::common::NativeHandle;
using ::aidl::android::hardware::common::fmq::MQDescriptor;
using ::aidl::android::hardware::common::fmq::SynchronizedReadWrite;
using ::android::AidlMessageQueue;
using ::ndk::ScopedAStatus;
using ::ndk::ScopedFileDescriptor;
using ::ndk::SpAIBinder;

using RequestQueue = AidlMessageQueue<int8_t, SynchronizedReadWrite>;

constexpr const char* kCameraProviderPrefix =
        "android.hardware.camera.provider.ICameraProvider/";
constexpr int32_t kHalPixelFormatBlob = 0x21;
constexpr int32_t kHalPixelFormatImplDefined = 0x22;
constexpr int32_t kHalPixelFormatYCbCr420_888 = 0x23;
constexpr int64_t kHighResolutionMinFrameDurationNs = 50000000;
constexpr int32_t kSamsungDefaultMaxFps = 30;

struct SamsungVendorTags {
    uint32_t pictureStreamConfigs = 0;
    uint32_t videoConfigs = 0;
    uint32_t cameraClient = 0;
};

struct SamsungCameraInfo {
    int32_t activeW = 0;
    int32_t activeH = 0;
    int32_t videoW = 0;
    int32_t videoH = 0;
    int32_t highFps = 0;
    bool origHasFpsSessionKey = false;
    bool initialized = false;
};

class MetadataEditor {
public:
    MetadataEditor() = default;
    ~MetadataEditor() { reset(); }

    MetadataEditor(const MetadataEditor&) = delete;
    MetadataEditor& operator=(const MetadataEditor&) = delete;

    bool load(const std::vector<uint8_t>& bytes) {
        reset();
        if (bytes.empty()) return false;
        const auto* raw = reinterpret_cast<const camera_metadata_t*>(bytes.data());
        if (validate_camera_metadata_structure(raw, nullptr) != 0) {
            return false;
        }
        mMeta = clone_camera_metadata(raw);
        return mMeta != nullptr;
    }

    std::vector<uint8_t> toBytes() const {
        if (mMeta == nullptr) return {};
        const size_t size = get_camera_metadata_size(mMeta);
        const auto* p = reinterpret_cast<const uint8_t*>(mMeta);
        return std::vector<uint8_t>(p, p + size);
    }

    bool find(uint32_t tag, camera_metadata_ro_entry_t* entry) const {
        if (mMeta == nullptr) return false;
        return find_camera_metadata_ro_entry(mMeta, tag, entry) == 0;
    }

    bool updateOrAdd(uint32_t tag, const void* data, size_t count, size_t elemSize) {
        if (mMeta == nullptr) return false;
        camera_metadata_entry_t entry;
        if (find_camera_metadata_entry(mMeta, tag, &entry) == 0) {
            if (count <= entry.count) {
                return update_camera_metadata_entry(mMeta, entry.index, data, count, nullptr) == 0;
            }
            if (!ensureCapacity(1, count * elemSize + 64)) return false;
            if (find_camera_metadata_entry(mMeta, tag, &entry) == 0) {
                if (delete_camera_metadata_entry(mMeta, entry.index) != 0) return false;
            }
            return add_camera_metadata_entry(mMeta, tag, data, count) == 0;
        }
        if (!ensureCapacity(1, count * elemSize + 64)) return false;
        return add_camera_metadata_entry(mMeta, tag, data, count) == 0;
    }

    bool erase(uint32_t tag) {
        if (mMeta == nullptr) return false;
        camera_metadata_entry_t entry;
        if (find_camera_metadata_entry(mMeta, tag, &entry) != 0) return false;
        return delete_camera_metadata_entry(mMeta, entry.index) == 0;
    }

private:
    void reset() {
        if (mMeta != nullptr) {
            free_camera_metadata(mMeta);
            mMeta = nullptr;
        }
    }

    bool ensureCapacity(size_t extraEntries, size_t extraData) {
        if (mMeta == nullptr) return false;
        const size_t entryCount = get_camera_metadata_entry_count(mMeta);
        const size_t entryCap = get_camera_metadata_entry_capacity(mMeta);
        const size_t dataCount = get_camera_metadata_data_count(mMeta);
        const size_t dataCap = get_camera_metadata_data_capacity(mMeta);
        if (entryCount + extraEntries <= entryCap && dataCount + extraData <= dataCap) {
            return true;
        }
        const size_t newEntryCap = std::max(entryCap * 2, entryCount + extraEntries + 8);
        const size_t newDataCap = std::max(dataCap * 2, dataCount + extraData + 256);
        camera_metadata_t* grown = allocate_camera_metadata(newEntryCap, newDataCap);
        if (grown == nullptr) return false;
        if (append_camera_metadata(grown, mMeta) != 0) {
            free_camera_metadata(grown);
            return false;
        }
        free_camera_metadata(mMeta);
        mMeta = grown;
        return true;
    }

    camera_metadata_t* mMeta = nullptr;
};

int64_t findBlobDuration(const std::vector<int64_t>& durations, int32_t width, int32_t height) {
    for (size_t i = 0; i + 3 < durations.size(); i += 4) {
        if (durations[i] == kHalPixelFormatBlob && durations[i + 1] == width &&
            durations[i + 2] == height) {
            return durations[i + 3];
        }
    }
    return -1;
}

int32_t getSamsungHighFpsVideoSize(const MetadataEditor& meta, uint32_t videoTag,
                                   int32_t* width, int32_t* height) {
    if (videoTag == 0) return 0;
    camera_metadata_ro_entry_t video{};
    if (!meta.find(videoTag, &video)) return 0;
    int32_t bestFps = 0;
    for (size_t i = 0; i + 5 < video.count; i += 6) {
        const int32_t fps = video.data.i32[i + 3];
        const int64_t area =
                static_cast<int64_t>(video.data.i32[i]) * video.data.i32[i + 1];
        if (fps <= kSamsungDefaultMaxFps || fps < bestFps ||
            (fps == bestFps && area <= static_cast<int64_t>(*width) * *height)) {
            continue;
        }
        bestFps = fps;
        *width = video.data.i32[i];
        *height = video.data.i32[i + 1];
    }
    return bestFps;
}

bool fitsSamsungHighFpsVideoSize(int64_t width, int64_t height, int64_t maxWidth,
                                 int64_t maxHeight) {
    return width * maxHeight == height * maxWidth && width <= maxWidth;
}

bool hasSamsungHighFpsVideoAspect(const SamsungCameraInfo& info, int32_t width, int32_t height) {
    if (info.highFps == 0 || info.videoW <= 0 || info.videoH <= 0) return true;
    const int64_t a = static_cast<int64_t>(width) * info.videoH;
    const int64_t b = static_cast<int64_t>(height) * info.videoW;
    // 1% slack for 16:9 sizes that don't divide evenly, like 4080x2296
    return (a > b ? a - b : b - a) * 100 <= a;
}

void stripSystemCameraCapability(MetadataEditor& meta) {
    camera_metadata_ro_entry_t capsEntry{};
    if (!meta.find(ANDROID_REQUEST_AVAILABLE_CAPABILITIES, &capsEntry) || capsEntry.count == 0) {
        return;
    }
    std::vector<uint8_t> caps;
    caps.reserve(capsEntry.count);
    bool removed = false;
    for (size_t i = 0; i < capsEntry.count; ++i) {
        if (capsEntry.data.u8[i] == ANDROID_REQUEST_AVAILABLE_CAPABILITIES_SYSTEM_CAMERA) {
            removed = true;
            continue;
        }
        caps.push_back(capsEntry.data.u8[i]);
    }
    if (removed) {
        meta.updateOrAdd(ANDROID_REQUEST_AVAILABLE_CAPABILITIES, caps.data(), caps.size(),
                         sizeof(uint8_t));
    }
}

void addSamsungRemosaicJpegSizes(MetadataEditor& meta, uint32_t pictureTag) {
    if (pictureTag == 0) return;
    camera_metadata_ro_entry_t picture{};
    camera_metadata_ro_entry_t activeArray{};
    camera_metadata_ro_entry_t configsEntry{};
    camera_metadata_ro_entry_t minEntry{};
    camera_metadata_ro_entry_t stallEntry{};
    if (!meta.find(pictureTag, &picture) ||
        !meta.find(ANDROID_SENSOR_INFO_ACTIVE_ARRAY_SIZE, &activeArray) ||
        !meta.find(ANDROID_SCALER_AVAILABLE_STREAM_CONFIGURATIONS, &configsEntry) ||
        !meta.find(ANDROID_SCALER_AVAILABLE_MIN_FRAME_DURATIONS, &minEntry) ||
        !meta.find(ANDROID_SCALER_AVAILABLE_STALL_DURATIONS, &stallEntry)) {
        return;
    }
    if (picture.count == 0 || activeArray.count != 4 || configsEntry.count == 0) return;

    const int32_t activeW = activeArray.data.i32[2];
    const int32_t activeH = activeArray.data.i32[3];
    const int64_t activeArea = static_cast<int64_t>(activeW) * activeH;

    std::vector<int32_t> configs(configsEntry.data.i32, configsEntry.data.i32 + configsEntry.count);
    std::vector<int64_t> minDurations(minEntry.data.i64, minEntry.data.i64 + minEntry.count);
    std::vector<int64_t> stallDurations(stallEntry.data.i64,
                                        stallEntry.data.i64 + stallEntry.count);

    const int64_t refMin = findBlobDuration(minDurations, activeW, activeH);
    const int64_t refStall = findBlobDuration(stallDurations, activeW, activeH);
    if (refMin < 0 || refStall < 0) return;

    bool added = false;
    for (size_t i = 0; i + 3 < picture.count; i += 4) {
        const int32_t format = picture.data.i32[i];
        const int32_t width = picture.data.i32[i + 1];
        const int32_t height = picture.data.i32[i + 2];
        const int32_t direction = picture.data.i32[i + 3];
        if (format != kHalPixelFormatBlob ||
            direction != ANDROID_SCALER_AVAILABLE_STREAM_CONFIGURATIONS_OUTPUT) {
            continue;
        }
        const int64_t area = static_cast<int64_t>(width) * height;
        if (area <= activeArea ||
            static_cast<int64_t>(width) * activeH != static_cast<int64_t>(height) * activeW) {
            continue;
        }
        if (findBlobDuration(minDurations, width, height) >= 0) continue;

        const double scale = static_cast<double>(area) / activeArea;
        int64_t minDuration = static_cast<int64_t>(refMin * scale);
        if (minDuration <= kHighResolutionMinFrameDurationNs) {
            minDuration = kHighResolutionMinFrameDurationNs + 1;
        }
        configs.insert(configs.end(), {format, width, height, direction});
        minDurations.insert(minDurations.end(), {format, width, height, minDuration});
        stallDurations.insert(stallDurations.end(),
                              {format, width, height, static_cast<int64_t>(refStall * scale)});
        ALOGI("exposing %dx%d jpeg from samsung picture configurations", width, height);
        added = true;
    }
    if (!added) return;

    meta.updateOrAdd(ANDROID_SCALER_AVAILABLE_STREAM_CONFIGURATIONS, configs.data(), configs.size(),
                     sizeof(int32_t));
    meta.updateOrAdd(ANDROID_SCALER_AVAILABLE_MIN_FRAME_DURATIONS, minDurations.data(),
                     minDurations.size(), sizeof(int64_t));
    meta.updateOrAdd(ANDROID_SCALER_AVAILABLE_STALL_DURATIONS, stallDurations.data(),
                     stallDurations.size(), sizeof(int64_t));

    // BURST_CAPTURE keeps sub-20fps sizes out of getOutputSizes(); apps opt in via high res.
    camera_metadata_ro_entry_t capsEntry{};
    std::vector<uint8_t> caps;
    if (meta.find(ANDROID_REQUEST_AVAILABLE_CAPABILITIES, &capsEntry)) {
        caps.assign(capsEntry.data.u8, capsEntry.data.u8 + capsEntry.count);
    }
    if (std::find(caps.begin(), caps.end(),
                  ANDROID_REQUEST_AVAILABLE_CAPABILITIES_BURST_CAPTURE) == caps.end()) {
        caps.push_back(ANDROID_REQUEST_AVAILABLE_CAPABILITIES_BURST_CAPTURE);
        meta.updateOrAdd(ANDROID_REQUEST_AVAILABLE_CAPABILITIES, caps.data(), caps.size(),
                         sizeof(uint8_t));
    }
}

void addSamsungHighFpsVideoRanges(MetadataEditor& meta, uint32_t videoTag,
                                  const SamsungCameraInfo& info) {
    if (info.highFps <= kSamsungDefaultMaxFps) return;

    camera_metadata_ro_entry_t rangesEntry{};
    camera_metadata_ro_entry_t minEntry{};
    if (!meta.find(ANDROID_CONTROL_AE_AVAILABLE_TARGET_FPS_RANGES, &rangesEntry) ||
        !meta.find(ANDROID_SCALER_AVAILABLE_MIN_FRAME_DURATIONS, &minEntry) ||
        rangesEntry.count == 0 || minEntry.count == 0) {
        return;
    }

    std::vector<int32_t> ranges(rangesEntry.data.i32, rangesEntry.data.i32 + rangesEntry.count);
    bool hasRange = false;
    for (size_t i = 0; i + 1 < ranges.size(); i += 2) {
        if (ranges[i] == info.highFps && ranges[i + 1] == info.highFps) {
            hasRange = true;
            break;
        }
    }
    if (!hasRange) {
        ranges.insert(ranges.end(), {info.highFps, info.highFps});
    }

    const int64_t frameDuration = 1000000000LL / info.highFps;
    std::vector<int64_t> minDurations(minEntry.data.i64, minEntry.data.i64 + minEntry.count);
    for (size_t i = 0; i + 3 < minDurations.size(); i += 4) {
        if (minDurations[i] != kHalPixelFormatImplDefined &&
            minDurations[i] != kHalPixelFormatYCbCr420_888) {
            continue;
        }
        if (!fitsSamsungHighFpsVideoSize(minDurations[i + 1], minDurations[i + 2], info.videoW,
                                         info.videoH)) {
            continue;
        }
        minDurations[i + 3] = std::min(minDurations[i + 3], frameDuration);
    }

    meta.updateOrAdd(ANDROID_CONTROL_AE_AVAILABLE_TARGET_FPS_RANGES, ranges.data(), ranges.size(),
                     sizeof(int32_t));
    meta.updateOrAdd(ANDROID_SCALER_AVAILABLE_MIN_FRAME_DURATIONS, minDurations.data(),
                     minDurations.size(), sizeof(int64_t));

    // Expose AE_TARGET_FPS_RANGE as a session key so cameraserver reconfigures cleanly on 60->30 drops.
    if (!info.origHasFpsSessionKey) {
        camera_metadata_ro_entry_t sessionEntry{};
        std::vector<int32_t> sessionKeys;
        if (meta.find(ANDROID_REQUEST_AVAILABLE_SESSION_KEYS, &sessionEntry)) {
            sessionKeys.assign(sessionEntry.data.i32, sessionEntry.data.i32 + sessionEntry.count);
        }
        if (std::find(sessionKeys.begin(), sessionKeys.end(),
                      ANDROID_CONTROL_AE_TARGET_FPS_RANGE) == sessionKeys.end()) {
            sessionKeys.push_back(ANDROID_CONTROL_AE_TARGET_FPS_RANGE);
            meta.updateOrAdd(ANDROID_REQUEST_AVAILABLE_SESSION_KEYS, sessionKeys.data(),
                             sessionKeys.size(), sizeof(int32_t));
        }
    }

    ALOGI("exposing %d fps video up to %dx%d from samsung video configurations", info.highFps,
          info.videoW, info.videoH);
}

void sanitizeSessionParams(CameraMetadata& params, const SamsungCameraInfo& info,
                           uint32_t cameraClientTag, int64_t maxOutputArea) {
    const bool needRemosaic =
            cameraClientTag != 0 && info.activeW > 0 && info.activeH > 0 &&
            maxOutputArea > static_cast<int64_t>(info.activeW) * info.activeH;
    const bool needStripFps = !info.origHasFpsSessionKey && info.highFps > kSamsungDefaultMaxFps;
    if (!needRemosaic && !needStripFps) return;

    MetadataEditor editor;
    if (!editor.load(params.metadata)) return;

    if (needStripFps) {
        editor.erase(ANDROID_CONTROL_AE_TARGET_FPS_RANGE);
    }
    if (needRemosaic) {
        const int32_t client = 1;
        if (!editor.updateOrAdd(cameraClientTag, &client, 1, sizeof(int32_t))) {
            ALOGW("failed to set samsung.android.control.cameraClient");
        }
    }
    params.metadata = editor.toBytes();
}

NativeHandle cloneNativeHandle(const NativeHandle& src) {
    NativeHandle dst;
    dst.ints = src.ints;
    dst.fds.reserve(src.fds.size());
    for (const auto& fd : src.fds) {
        dst.fds.emplace_back(fd.get() >= 0 ? dup(fd.get()) : -1);
    }
    return dst;
}

StreamBuffer cloneStreamBuffer(const StreamBuffer& src) {
    StreamBuffer dst;
    dst.streamId = src.streamId;
    dst.bufferId = src.bufferId;
    dst.buffer = cloneNativeHandle(src.buffer);
    dst.status = src.status;
    dst.acquireFence = cloneNativeHandle(src.acquireFence);
    dst.releaseFence = cloneNativeHandle(src.releaseFence);
    return dst;
}

CaptureRequest cloneCaptureRequest(const CaptureRequest& src) {
    CaptureRequest dst;
    dst.frameNumber = src.frameNumber;
    dst.fmqSettingsSize = src.fmqSettingsSize;
    dst.settings = src.settings;
    dst.inputBuffer = cloneStreamBuffer(src.inputBuffer);
    dst.inputWidth = src.inputWidth;
    dst.inputHeight = src.inputHeight;
    dst.outputBuffers.reserve(src.outputBuffers.size());
    for (const auto& buf : src.outputBuffers) {
        dst.outputBuffers.push_back(cloneStreamBuffer(buf));
    }
    dst.physicalCameraSettings = src.physicalCameraSettings;
    return dst;
}

class ProxyCameraDeviceSession : public BnCameraDeviceSession {
public:
    ProxyCameraDeviceSession(std::shared_ptr<ICameraDeviceSession> real,
                             const SamsungVendorTags& tags,
                             const SamsungCameraInfo& info)
        : mReal(std::move(real)), mTags(tags), mInfo(info) {}

    ScopedAStatus close() override { return mReal->close(); }

    ScopedAStatus configureStreams(const StreamConfiguration& requestedConfiguration,
                                   std::vector<HalStream>* _aidl_return) override {
        StreamConfiguration cfg = prepareStreamConfig(requestedConfiguration);
        return mReal->configureStreams(cfg, _aidl_return);
    }

    ScopedAStatus configureStreamsV2(const StreamConfiguration& requestedConfiguration,
                                     ConfigureStreamsRet* _aidl_return) override {
        StreamConfiguration cfg = prepareStreamConfig(requestedConfiguration);
        return mReal->configureStreamsV2(cfg, _aidl_return);
    }

    ScopedAStatus constructDefaultRequestSettings(RequestTemplate type,
                                                  CameraMetadata* _aidl_return) override {
        return mReal->constructDefaultRequestSettings(type, _aidl_return);
    }

    ScopedAStatus flush() override { return mReal->flush(); }

    ScopedAStatus getCaptureRequestMetadataQueue(
            MQDescriptor<int8_t, SynchronizedReadWrite>* _aidl_return) override {
        MQDescriptor<int8_t, SynchronizedReadWrite> halDesc;
        ScopedAStatus status = mReal->getCaptureRequestMetadataQueue(&halDesc);
        if (!status.isOk()) return status;

        std::lock_guard<std::mutex> lock(mLock);
        mHalReqQueue = std::make_unique<RequestQueue>(halDesc, false);
        mClientReqQueue = std::make_unique<RequestQueue>(mHalReqQueue->getQuantumCount(), false);
        *_aidl_return = mClientReqQueue->dupeDesc();
        return ScopedAStatus::ok();
    }

    ScopedAStatus getCaptureResultMetadataQueue(
            MQDescriptor<int8_t, SynchronizedReadWrite>* _aidl_return) override {
        return mReal->getCaptureResultMetadataQueue(_aidl_return);
    }

    ScopedAStatus isReconfigurationRequired(const CameraMetadata& oldSessionParams,
                                            const CameraMetadata& newSessionParams,
                                            bool* _aidl_return) override {
        {
            std::lock_guard<std::mutex> lock(mLock);
            if (mVideoFpsEnabled && mHalLastFps > kSamsungDefaultMaxFps) {
                MetadataEditor newMeta;
                camera_metadata_ro_entry_t fpsEntry{};
                if (newMeta.load(newSessionParams.metadata) &&
                    newMeta.find(ANDROID_CONTROL_AE_TARGET_FPS_RANGE, &fpsEntry) &&
                    fpsEntry.count == 2 && fpsEntry.data.i32[1] <= kSamsungDefaultMaxFps) {
                    *_aidl_return = true;
                    return ScopedAStatus::ok();
                }
            }
        }

        if (!mInfo.origHasFpsSessionKey && mInfo.highFps > kSamsungDefaultMaxFps) {
            CameraMetadata oldCopy = oldSessionParams;
            CameraMetadata newCopy = newSessionParams;
            sanitizeSessionParams(oldCopy, mInfo, 0, 0);
            sanitizeSessionParams(newCopy, mInfo, 0, 0);
            return mReal->isReconfigurationRequired(oldCopy, newCopy, _aidl_return);
        }
        return mReal->isReconfigurationRequired(oldSessionParams, newSessionParams, _aidl_return);
    }

    ScopedAStatus processCaptureRequest(const std::vector<CaptureRequest>& requests,
                                        const std::vector<BufferCache>& cachesToRemove,
                                        int32_t* _aidl_return) override {
        std::lock_guard<std::mutex> lock(mLock);

        struct ProcessedMeta {
            bool useFmq = false;
            bool sizeChanged = false;
            bool inlineChanged = false;
            std::vector<uint8_t> bytes;
        };
        std::vector<ProcessedMeta> processed(requests.size());
        bool needClone = false;

        for (size_t i = 0; i < requests.size(); ++i) {
            const auto& req = requests[i];
            auto& out = processed[i];
            out.useFmq = req.fmqSettingsSize > 0;

            if (out.useFmq && mClientReqQueue != nullptr) {
                out.bytes.resize(static_cast<size_t>(req.fmqSettingsSize));
                if (!mClientReqQueue->read(reinterpret_cast<int8_t*>(out.bytes.data()),
                                           out.bytes.size())) {
                    ALOGE("failed to read %lld bytes from client request FMQ",
                          static_cast<long long>(req.fmqSettingsSize));
                    out.bytes.clear();
                }
            } else if (!req.settings.metadata.empty()) {
                out.bytes = req.settings.metadata;
            }

            if (!out.bytes.empty()) {
                mLastAppSettings = out.bytes;
            }

            if (mVideoFpsEnabled) {
                if (!out.bytes.empty()) {
                    const size_t origSize = out.bytes.size();
                    const bool modified = applyFpsCap(out.bytes);
                    if (modified) {
                        if (out.useFmq) {
                            out.sizeChanged = (out.bytes.size() != origSize);
                        } else {
                            out.inlineChanged = true;
                        }
                    }
                } else if (mNeedsRestore && !mLastAppSettings.empty()) {
                    out.bytes = mLastAppSettings;
                    applyFpsCap(out.bytes);
                    if (mClientReqQueue != nullptr && mHalReqQueue != nullptr) {
                        out.useFmq = true;
                        out.sizeChanged = true;
                    } else {
                        out.inlineChanged = true;
                    }
                }
            }

            if (out.sizeChanged || out.inlineChanged) {
                needClone = true;
            }
        }

        if (!needClone) {
            for (const auto& out : processed) {
                if (out.useFmq && mHalReqQueue != nullptr && !out.bytes.empty()) {
                    if (!mHalReqQueue->write(reinterpret_cast<const int8_t*>(out.bytes.data()),
                                             out.bytes.size())) {
                        ALOGE("failed to write %zu bytes to HAL request FMQ", out.bytes.size());
                    }
                }
            }
            return mReal->processCaptureRequest(requests, cachesToRemove, _aidl_return);
        }

        std::vector<CaptureRequest> modifiedRequests;
        modifiedRequests.reserve(requests.size());
        for (size_t i = 0; i < requests.size(); ++i) {
            CaptureRequest copy = cloneCaptureRequest(requests[i]);
            auto& out = processed[i];
            if (out.useFmq && mHalReqQueue != nullptr && !out.bytes.empty()) {
                if (!mHalReqQueue->write(reinterpret_cast<const int8_t*>(out.bytes.data()),
                                         out.bytes.size())) {
                    ALOGE("failed to write %zu bytes to HAL request FMQ", out.bytes.size());
                }
                copy.fmqSettingsSize = static_cast<int64_t>(out.bytes.size());
            } else if (out.inlineChanged) {
                copy.settings.metadata = std::move(out.bytes);
            }
            modifiedRequests.push_back(std::move(copy));
        }
        return mReal->processCaptureRequest(modifiedRequests, cachesToRemove, _aidl_return);
    }

    ScopedAStatus signalStreamFlush(const std::vector<int32_t>& streamIds,
                                    int32_t streamConfigCounter) override {
        return mReal->signalStreamFlush(streamIds, streamConfigCounter);
    }

    ScopedAStatus switchToOffline(const std::vector<int32_t>& streamsToKeep,
                                  CameraOfflineSessionInfo* offlineSessionInfo,
                                  std::shared_ptr<ICameraOfflineSession>* _aidl_return) override {
        return mReal->switchToOffline(streamsToKeep, offlineSessionInfo, _aidl_return);
    }

    ScopedAStatus repeatingRequestEnd(int32_t frameNumber,
                                      const std::vector<int32_t>& streamIds) override {
        return mReal->repeatingRequestEnd(frameNumber, streamIds);
    }

private:
    StreamConfiguration prepareStreamConfig(const StreamConfiguration& src) {
        StreamConfiguration cfg = src;
        int64_t maxOutputArea = 0;
        bool videoAspect = true;
        for (const auto& s : cfg.streams) {
            if (s.streamType != StreamType::OUTPUT) continue;
            maxOutputArea = std::max(maxOutputArea,
                                     static_cast<int64_t>(s.width) * s.height);
            if (!hasSamsungHighFpsVideoAspect(mInfo, s.width, s.height)) {
                videoAspect = false;
            }
        }
        sanitizeSessionParams(cfg.sessionParams, mInfo, mTags.cameraClient, maxOutputArea);

        std::lock_guard<std::mutex> lock(mLock);
        mVideoFpsEnabled = (cfg.operationMode != StreamConfigurationMode::CONSTRAINED_HIGH_SPEED_MODE) &&
                           (mInfo.highFps > kSamsungDefaultMaxFps);
        mMaxFps = videoAspect ? 0 : kSamsungDefaultMaxFps;
        mFpsRestart = true;
        mNeedsRestore = false;
        mLastAppSettings.clear();
        return cfg;
    }

    bool applyFpsCap(std::vector<uint8_t>& bytes) {
        MetadataEditor editor;
        camera_metadata_ro_entry_t entry{};
        if (!editor.load(bytes) ||
            !editor.find(ANDROID_CONTROL_AE_TARGET_FPS_RANGE, &entry) ||
            entry.count != 2) {
            mFpsRestart = false;
            mNeedsRestore = false;
            return false;
        }

        int32_t range[2] = {entry.data.i32[0], entry.data.i32[1]};
        if (range[1] == 0) {
            mFpsRestart = false;
            mNeedsRestore = false;
            return false;
        }

        const bool restart = mFpsRestart;
        mFpsRestart = false;
        int32_t cap = mMaxFps;
        if (restart && mHalLastFps > kSamsungDefaultMaxFps) {
            cap = kSamsungDefaultMaxFps;
        }

        bool modified = false;
        if (cap != 0 && range[1] > cap) {
            range[0] = std::min(range[0], cap);
            range[1] = cap;
            editor.updateOrAdd(ANDROID_CONTROL_AE_TARGET_FPS_RANGE, range, 2, sizeof(int32_t));
            bytes = editor.toBytes();
            modified = true;
            mNeedsRestore = (restart && mMaxFps == 0);
        } else {
            mNeedsRestore = false;
        }

        mHalLastFps = range[1];
        return modified;
    }

    std::shared_ptr<ICameraDeviceSession> mReal;
    SamsungVendorTags mTags;
    SamsungCameraInfo mInfo;

    std::mutex mLock;
    std::unique_ptr<RequestQueue> mHalReqQueue;
    std::unique_ptr<RequestQueue> mClientReqQueue;
    bool mVideoFpsEnabled = false;
    int32_t mMaxFps = 0;
    bool mFpsRestart = false;
    bool mNeedsRestore = false;
    int32_t mHalLastFps = 0;
    std::vector<uint8_t> mLastAppSettings;
};

class ProxyCameraDevice : public BnCameraDevice {
public:
    ProxyCameraDevice(std::shared_ptr<ICameraDevice> real, const SamsungVendorTags& tags)
        : mReal(std::move(real)), mTags(tags) {}

    ScopedAStatus getCameraCharacteristics(CameraMetadata* _aidl_return) override {
        ScopedAStatus status = mReal->getCameraCharacteristics(_aidl_return);
        if (!status.isOk()) return status;

        MetadataEditor editor;
        if (!editor.load(_aidl_return->metadata)) return status;

        cacheInfoLocked(editor);
        stripSystemCameraCapability(editor);
        addSamsungRemosaicJpegSizes(editor, mTags.pictureStreamConfigs);
        {
            std::lock_guard<std::mutex> lock(mInfoLock);
            addSamsungHighFpsVideoRanges(editor, mTags.videoConfigs, mInfo);
        }
        _aidl_return->metadata = editor.toBytes();
        return ScopedAStatus::ok();
    }

    ScopedAStatus getPhysicalCameraCharacteristics(const std::string& physicalCameraId,
                                                   CameraMetadata* _aidl_return) override {
        return mReal->getPhysicalCameraCharacteristics(physicalCameraId, _aidl_return);
    }

    ScopedAStatus getResourceCost(CameraResourceCost* _aidl_return) override {
        return mReal->getResourceCost(_aidl_return);
    }

    ScopedAStatus isStreamCombinationSupported(const StreamConfiguration& streams,
                                               bool* _aidl_return) override {
        StreamConfiguration cfg = prepareProbeConfig(streams);
        return mReal->isStreamCombinationSupported(cfg, _aidl_return);
    }

    ScopedAStatus open(const std::shared_ptr<ICameraDeviceCallback>& callback,
                       std::shared_ptr<ICameraDeviceSession>* _aidl_return) override {
        ensureInfoInitialized();
        std::shared_ptr<ICameraDeviceSession> realSession;
        ScopedAStatus status = mReal->open(callback, &realSession);
        if (!status.isOk() || realSession == nullptr) return status;

        SamsungCameraInfo infoCopy;
        {
            std::lock_guard<std::mutex> lock(mInfoLock);
            infoCopy = mInfo;
        }
        auto proxy = ndk::SharedRefBase::make<ProxyCameraDeviceSession>(realSession, mTags,
                                                                        infoCopy);
        AIBinder* ext = nullptr;
        if (AIBinder_getExtension(realSession->asBinder().get(), &ext) == STATUS_OK &&
            ext != nullptr) {
            SpAIBinder extHolder(ext);
            AIBinder_setExtension(proxy->asBinder().get(), extHolder.get());
        }
        *_aidl_return = proxy;
        return ScopedAStatus::ok();
    }

    ScopedAStatus openInjectionSession(const std::shared_ptr<ICameraDeviceCallback>& callback,
                                       std::shared_ptr<ICameraInjectionSession>* _aidl_return) override {
        return mReal->openInjectionSession(callback, _aidl_return);
    }

    ScopedAStatus setTorchMode(bool on) override { return mReal->setTorchMode(on); }

    ScopedAStatus turnOnTorchWithStrengthLevel(int32_t torchStrength) override {
        return mReal->turnOnTorchWithStrengthLevel(torchStrength);
    }

    ScopedAStatus getTorchStrengthLevel(int32_t* _aidl_return) override {
        return mReal->getTorchStrengthLevel(_aidl_return);
    }

    ScopedAStatus constructDefaultRequestSettings(RequestTemplate type,
                                                  CameraMetadata* _aidl_return) override {
        return mReal->constructDefaultRequestSettings(type, _aidl_return);
    }

    ScopedAStatus isStreamCombinationWithSettingsSupported(const StreamConfiguration& streams,
                                                           bool* _aidl_return) override {
        StreamConfiguration cfg = prepareProbeConfig(streams);
        return mReal->isStreamCombinationWithSettingsSupported(cfg, _aidl_return);
    }

    ScopedAStatus getSessionCharacteristics(const StreamConfiguration& sessionConfig,
                                            CameraMetadata* _aidl_return) override {
        StreamConfiguration cfg = prepareProbeConfig(sessionConfig);
        return mReal->getSessionCharacteristics(cfg, _aidl_return);
    }

private:
    void cacheInfoLocked(const MetadataEditor& editor) {
        std::lock_guard<std::mutex> lock(mInfoLock);
        if (mInfo.initialized) return;

        camera_metadata_ro_entry_t activeArray{};
        if (editor.find(ANDROID_SENSOR_INFO_ACTIVE_ARRAY_SIZE, &activeArray) &&
            activeArray.count == 4) {
            mInfo.activeW = activeArray.data.i32[2];
            mInfo.activeH = activeArray.data.i32[3];
        }
        mInfo.highFps = getSamsungHighFpsVideoSize(editor, mTags.videoConfigs,
                                                   &mInfo.videoW, &mInfo.videoH);
        camera_metadata_ro_entry_t sessionEntry{};
        if (editor.find(ANDROID_REQUEST_AVAILABLE_SESSION_KEYS, &sessionEntry)) {
            for (size_t i = 0; i < sessionEntry.count; ++i) {
                if (sessionEntry.data.i32[i] == ANDROID_CONTROL_AE_TARGET_FPS_RANGE) {
                    mInfo.origHasFpsSessionKey = true;
                    break;
                }
            }
        }
        mInfo.initialized = true;
    }

    void ensureInfoInitialized() {
        {
            std::lock_guard<std::mutex> lock(mInfoLock);
            if (mInfo.initialized) return;
        }
        CameraMetadata raw;
        if (mReal->getCameraCharacteristics(&raw).isOk()) {
            MetadataEditor editor;
            if (editor.load(raw.metadata)) {
                cacheInfoLocked(editor);
            }
        }
    }

    StreamConfiguration prepareProbeConfig(const StreamConfiguration& src) {
        ensureInfoInitialized();
        StreamConfiguration cfg = src;
        int64_t maxOutputArea = 0;
        for (const auto& s : cfg.streams) {
            if (s.streamType == StreamType::OUTPUT) {
                maxOutputArea = std::max(maxOutputArea,
                                         static_cast<int64_t>(s.width) * s.height);
            }
        }
        SamsungCameraInfo infoCopy;
        {
            std::lock_guard<std::mutex> lock(mInfoLock);
            infoCopy = mInfo;
        }
        sanitizeSessionParams(cfg.sessionParams, infoCopy, mTags.cameraClient, maxOutputArea);
        return cfg;
    }

    std::shared_ptr<ICameraDevice> mReal;
    SamsungVendorTags mTags;
    std::mutex mInfoLock;
    SamsungCameraInfo mInfo;
};

class ProxyCameraProvider : public BnCameraProvider {
public:
    ProxyCameraProvider(std::shared_ptr<ICameraProvider> real, SpAIBinder sehExt)
        : mReal(std::move(real)), mSehExt(std::move(sehExt)) {}

    ScopedAStatus setCallback(const std::shared_ptr<ICameraProviderCallback>& callback) override {
        return mReal->setCallback(callback);
    }

    ScopedAStatus getVendorTags(std::vector<VendorTagSection>* _aidl_return) override {
        ScopedAStatus status = mReal->getVendorTags(_aidl_return);
        if (status.isOk() && _aidl_return != nullptr) {
            cacheVendorTags(*_aidl_return);
        }
        return status;
    }

    ScopedAStatus getCameraIdList(std::vector<std::string>* _aidl_return) override {
        if (mSehExt.get() != nullptr && _aidl_return != nullptr) {
            AParcel* in = nullptr;
            AParcel* out = nullptr;
            if (AIBinder_prepareTransaction(mSehExt.get(), &in) == STATUS_OK &&
                AIBinder_transact(mSehExt.get(), FIRST_CALL_TRANSACTION, &in, &out, 0) ==
                        STATUS_OK &&
                out != nullptr) {
                int32_t exception = -1;
                std::vector<std::string> allDevices;
                if (AParcel_readInt32(out, &exception) == STATUS_OK && exception == 0 &&
                    ::ndk::AParcel_readData(out, &allDevices) == STATUS_OK &&
                    !allDevices.empty()) {
                    AParcel_delete(out);
                    *_aidl_return = std::move(allDevices);
                    return ScopedAStatus::ok();
                }
            }
            if (out != nullptr) AParcel_delete(out);
        }
        return mReal->getCameraIdList(_aidl_return);
    }

    ScopedAStatus getCameraDeviceInterface(const std::string& cameraDeviceName,
                                           std::shared_ptr<ICameraDevice>* _aidl_return) override {
        ensureVendorTagsLoaded();
        std::shared_ptr<ICameraDevice> realDevice;
        ScopedAStatus status = mReal->getCameraDeviceInterface(cameraDeviceName, &realDevice);
        if (!status.isOk() || realDevice == nullptr) return status;

        SamsungVendorTags tagsCopy;
        {
            std::lock_guard<std::mutex> lock(mTagsLock);
            tagsCopy = mTags;
        }
        *_aidl_return = ndk::SharedRefBase::make<ProxyCameraDevice>(std::move(realDevice),
                                                                    tagsCopy);
        return ScopedAStatus::ok();
    }

    ScopedAStatus notifyDeviceStateChange(int64_t deviceState) override {
        return mReal->notifyDeviceStateChange(deviceState);
    }

    ScopedAStatus getConcurrentCameraIds(
            std::vector<ConcurrentCameraIdCombination>* _aidl_return) override {
        return mReal->getConcurrentCameraIds(_aidl_return);
    }

    ScopedAStatus isConcurrentStreamCombinationSupported(
            const std::vector<CameraIdAndStreamCombination>& configs,
            bool* _aidl_return) override {
        return mReal->isConcurrentStreamCombinationSupported(configs, _aidl_return);
    }

private:
    void cacheVendorTags(const std::vector<VendorTagSection>& sections) {
        std::lock_guard<std::mutex> lock(mTagsLock);
        for (const auto& sec : sections) {
            if (sec.sectionName == "samsung.android.scaler") {
                for (const auto& t : sec.tags) {
                    if (t.tagName == "availablePictureStreamConfigurations") {
                        mTags.pictureStreamConfigs = static_cast<uint32_t>(t.tagId);
                    } else if (t.tagName == "availableVideoConfigurations") {
                        mTags.videoConfigs = static_cast<uint32_t>(t.tagId);
                    }
                }
            } else if (sec.sectionName == "samsung.android.control") {
                for (const auto& t : sec.tags) {
                    if (t.tagName == "cameraClient") {
                        mTags.cameraClient = static_cast<uint32_t>(t.tagId);
                    }
                }
            }
        }
        mTagsLoaded = true;
    }

    void ensureVendorTagsLoaded() {
        {
            std::lock_guard<std::mutex> lock(mTagsLock);
            if (mTagsLoaded) return;
        }
        std::vector<VendorTagSection> sections;
        if (mReal->getVendorTags(&sections).isOk()) {
            cacheVendorTags(sections);
        }
    }

    std::shared_ptr<ICameraProvider> mReal;
    SpAIBinder mSehExt;
    std::mutex mTagsLock;
    SamsungVendorTags mTags;
    bool mTagsLoaded = false;
};

using AddServiceFn = binder_status_t (*)(AIBinder*, const char*);

AddServiceFn getRealAddService() {
    static AddServiceFn fn = []() -> AddServiceFn {
        void* sym = dlvsym(RTLD_NEXT, "AServiceManager_addService", "LIBBINDER_NDK");
        if (sym == nullptr) {
            sym = dlsym(RTLD_NEXT, "AServiceManager_addService");
        }
        return reinterpret_cast<AddServiceFn>(sym);
    }();
    return fn;
}

std::mutex gProvidersLock;
std::vector<std::shared_ptr<ProxyCameraProvider>> gProviders;

}  // namespace

extern "C" binder_status_t AServiceManager_addService(AIBinder* binder, const char* instance) {
    AddServiceFn realAddService = getRealAddService();
    if (realAddService == nullptr) {
        ALOGE("failed to resolve real AServiceManager_addService");
        return STATUS_UNKNOWN_ERROR;
    }

    if (binder == nullptr || instance == nullptr ||
        std::strncmp(instance, kCameraProviderPrefix, std::strlen(kCameraProviderPrefix)) != 0) {
        return realAddService(binder, instance);
    }

    AIBinder* ext = nullptr;
    if (AIBinder_getExtension(binder, &ext) != STATUS_OK) {
        ext = nullptr;
    }
    SpAIBinder sehExt(ext);

    AIBinder_incStrong(binder);
    auto realProvider = ICameraProvider::fromBinder(SpAIBinder(binder));
    if (realProvider == nullptr) {
        ALOGE("failed to wrap ICameraProvider for %s", instance);
        return realAddService(binder, instance);
    }

    auto proxy = ndk::SharedRefBase::make<ProxyCameraProvider>(std::move(realProvider), sehExt);
    if (sehExt.get() != nullptr) {
        AIBinder_setExtension(proxy->asBinder().get(), sehExt.get());
    }

    {
        std::lock_guard<std::mutex> lock(gProvidersLock);
        gProviders.push_back(proxy);
    }

    ALOGI("registered AIDL camera provider shim for %s", instance);
    return realAddService(proxy->asBinder().get(), instance);
}
