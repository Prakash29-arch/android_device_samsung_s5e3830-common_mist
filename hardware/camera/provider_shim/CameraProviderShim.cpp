//
// SPDX-FileCopyrightText: 2026 Langsdorff
// SPDX-License-Identifier: Apache-2.0
//

#define LOG_TAG "CameraProviderShim"

#include "MetadataEditor.h"
#include "SamsungCameraTweaks.h"

#include <aidl/android/hardware/camera/common/Status.h>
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
#include <fcntl.h>
#include <fmq/AidlMessageQueue.h>
#include <log/log.h>

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

namespace {

using ::aidl::android::hardware::camera::common::CameraResourceCost;
using ::aidl::android::hardware::camera::common::Status;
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
using ::ndk::SpAIBinder;

using namespace ::samsung_camera_shim;
using RequestQueue = AidlMessageQueue<int8_t, SynchronizedReadWrite>;

constexpr const char* kCameraProviderPrefix =
        "android.hardware.camera.provider.ICameraProvider/";

struct AParcelDeleter {
    void operator()(AParcel* p) const {
        if (p != nullptr) AParcel_delete(p);
    }
};
using ScopedAParcel = std::unique_ptr<AParcel, AParcelDeleter>;

SpAIBinder getBinderExtension(AIBinder* binder) {
    if (binder == nullptr) return SpAIBinder();
    AIBinder* ext = nullptr;
    if (AIBinder_getExtension(binder, &ext) != STATUS_OK || ext == nullptr) {
        return SpAIBinder();
    }
    return SpAIBinder(ext);
}

NativeHandle cloneNativeHandle(const NativeHandle& src) {
    NativeHandle dst;
    dst.ints = src.ints;
    dst.fds.reserve(src.fds.size());
    for (const auto& fd : src.fds) {
        const int dupFd = fd.get() >= 0 ? fcntl(fd.get(), F_DUPFD_CLOEXEC, 0) : -1;
        dst.fds.emplace_back(dupFd);
    }
    return dst;
}

::aidl::android::hardware::camera::device::StreamBuffer cloneStreamBuffer(
        const ::aidl::android::hardware::camera::device::StreamBuffer& src) {
    ::aidl::android::hardware::camera::device::StreamBuffer dst;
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
                             const SamsungCameraInfo& info,
                             SpAIBinder ext)
        : mReal(std::move(real)), mTags(tags), mInfo(info), mExt(std::move(ext)) {}

    ScopedAStatus close() override { return mReal->close(); }

    ScopedAStatus configureStreams(const StreamConfiguration& requestedConfiguration,
                                   std::vector<HalStream>* _aidl_return) override {
        PendingSessionState pending;
        StreamConfiguration cfg = prepareStreamConfig(requestedConfiguration, &pending);
        ScopedAStatus status = mReal->configureStreams(cfg, _aidl_return);
        if (status.isOk()) {
            commitSessionState(pending);
        }
        return status;
    }

    ScopedAStatus configureStreamsV2(const StreamConfiguration& requestedConfiguration,
                                     ConfigureStreamsRet* _aidl_return) override {
        PendingSessionState pending;
        StreamConfiguration cfg = prepareStreamConfig(requestedConfiguration, &pending);
        ScopedAStatus status = mReal->configureStreamsV2(cfg, _aidl_return);
        if (status.isOk()) {
            commitSessionState(pending);
        }
        return status;
    }

    ScopedAStatus constructDefaultRequestSettings(RequestTemplate type,
                                                  CameraMetadata* _aidl_return) override {
        return mReal->constructDefaultRequestSettings(type, _aidl_return);
    }

    ScopedAStatus flush() override { return mReal->flush(); }

    ScopedAStatus getCaptureRequestMetadataQueue(
            MQDescriptor<int8_t, SynchronizedReadWrite>* _aidl_return) override {
        if (mInfo.highFps <= kSamsungDefaultMaxFps) {
            return mReal->getCaptureRequestMetadataQueue(_aidl_return);
        }

        MQDescriptor<int8_t, SynchronizedReadWrite> halDesc;
        ScopedAStatus status = mReal->getCaptureRequestMetadataQueue(&halDesc);
        if (!status.isOk()) return status;

        auto halQueue = std::make_unique<RequestQueue>(halDesc, false);
        if (!halQueue->isValid()) {
            ALOGW("HAL request FMQ invalid, passing through directly");
            *_aidl_return = std::move(halDesc);
            return ScopedAStatus::ok();
        }
        auto clientQueue = std::make_unique<RequestQueue>(halQueue->getQuantumCount(), false);
        if (!clientQueue->isValid()) {
            ALOGW("client request FMQ allocation failed, passing through directly");
            *_aidl_return = std::move(halDesc);
            return ScopedAStatus::ok();
        }

        std::lock_guard<std::mutex> lock(mLock);
        mHalReqQueue = std::move(halQueue);
        mClientReqQueue = std::move(clientQueue);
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
            if (mVideoFpsEnabled && mHalLastFps > kSamsungDefaultMaxFps &&
                !sessionParamsHaveHighFps(newSessionParams.metadata)) {
                *_aidl_return = true;
                return ScopedAStatus::ok();
            }
        }

        if (!mInfo.origHasFpsSessionKey && mInfo.highFps > kSamsungDefaultMaxFps) {
            CameraMetadata oldCopy = oldSessionParams;
            CameraMetadata newCopy = newSessionParams;
            sanitizeSessionParams(oldCopy.metadata, mInfo, 0, 0);
            sanitizeSessionParams(newCopy.metadata, mInfo, 0, 0);
            return mReal->isReconfigurationRequired(oldCopy, newCopy, _aidl_return);
        }
        return mReal->isReconfigurationRequired(oldSessionParams, newSessionParams, _aidl_return);
    }

    ScopedAStatus processCaptureRequest(const std::vector<CaptureRequest>& requests,
                                        const std::vector<BufferCache>& cachesToRemove,
                                        int32_t* _aidl_return) override {
        std::lock_guard<std::mutex> lock(mLock);

        if (!mVideoFpsEnabled && mClientReqQueue == nullptr) {
            return mReal->processCaptureRequest(requests, cachesToRemove, _aidl_return);
        }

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
                    return ScopedAStatus::fromServiceSpecificError(
                            static_cast<int32_t>(Status::INTERNAL_ERROR));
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
                    if (applyFpsCap(out.bytes)) {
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

        size_t totalFmqBytes = 0;
        for (const auto& out : processed) {
            if (out.useFmq && !out.bytes.empty()) {
                totalFmqBytes += out.bytes.size();
            }
        }
        if (totalFmqBytes > 0 &&
            (mHalReqQueue == nullptr || mHalReqQueue->availableToWrite() < totalFmqBytes)) {
            ALOGW("HAL request FMQ space low (%zu needed), falling back to inline", totalFmqBytes);
            for (auto& out : processed) {
                if (out.useFmq && !out.bytes.empty()) {
                    out.useFmq = false;
                    out.inlineChanged = true;
                    needClone = true;
                }
            }
        }

        for (auto& out : processed) {
            if (out.useFmq && mHalReqQueue != nullptr && !out.bytes.empty()) {
                if (!mHalReqQueue->write(reinterpret_cast<const int8_t*>(out.bytes.data()),
                                         out.bytes.size())) {
                    ALOGE("failed to write %zu bytes to HAL request FMQ, falling back to inline",
                          out.bytes.size());
                    out.useFmq = false;
                    out.inlineChanged = true;
                    needClone = true;
                }
            }
        }

        if (!needClone) {
            return mReal->processCaptureRequest(requests, cachesToRemove, _aidl_return);
        }

        std::vector<CaptureRequest> modifiedRequests;
        modifiedRequests.reserve(requests.size());
        for (size_t i = 0; i < requests.size(); ++i) {
            CaptureRequest copy = cloneCaptureRequest(requests[i]);
            auto& out = processed[i];
            if (out.useFmq) {
                copy.fmqSettingsSize = static_cast<int64_t>(out.bytes.size());
            } else if (out.inlineChanged) {
                copy.fmqSettingsSize = 0;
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

protected:
    SpAIBinder createBinder() override {
        SpAIBinder binder = BnCameraDeviceSession::createBinder();
        if (binder.get() != nullptr && mExt.get() != nullptr) {
            AIBinder_setExtension(binder.get(), mExt.get());
        }
        return binder;
    }

private:
    struct PendingSessionState {
        bool videoFpsEnabled = false;
        int32_t maxFps = 0;
    };

    StreamConfiguration prepareStreamConfig(const StreamConfiguration& src,
                                            PendingSessionState* pending) {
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
        sanitizeSessionParams(cfg.sessionParams.metadata, mInfo, mTags.cameraClient, maxOutputArea);

        pending->videoFpsEnabled =
                (cfg.operationMode != StreamConfigurationMode::CONSTRAINED_HIGH_SPEED_MODE) &&
                (mInfo.highFps > kSamsungDefaultMaxFps);
        pending->maxFps = videoAspect ? 0 : kSamsungDefaultMaxFps;
        return cfg;
    }

    void commitSessionState(const PendingSessionState& pending) {
        std::lock_guard<std::mutex> lock(mLock);
        mVideoFpsEnabled = pending.videoFpsEnabled;
        mMaxFps = pending.maxFps;
        mFpsRestart = true;
        mNeedsRestore = false;
        mLastAppSettings.clear();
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

        // Guard against mid-stream 60->30fps drops which crash the ISP/kernel.
        if (!restart && mHalLastFps > kSamsungDefaultMaxFps && range[1] <= kSamsungDefaultMaxFps) {
            ALOGW("clamping mid-stream fps drop %d->%d to %d", mHalLastFps, range[1],
                  mHalLastFps);
            range[0] = mHalLastFps;
            range[1] = mHalLastFps;
            editor.updateOrAdd(ANDROID_CONTROL_AE_TARGET_FPS_RANGE, range, 2, sizeof(int32_t));
            bytes = editor.toBytes();
            mNeedsRestore = false;
            return true;
        }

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
    SpAIBinder mExt;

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
    ProxyCameraDevice(std::shared_ptr<ICameraDevice> real, const SamsungVendorTags& tags,
                      SpAIBinder ext)
        : mReal(std::move(real)), mTags(tags), mExt(std::move(ext)) {}

    ScopedAStatus getCameraCharacteristics(CameraMetadata* _aidl_return) override {
        ScopedAStatus status = mReal->getCameraCharacteristics(_aidl_return);
        if (!status.isOk()) return status;

        MetadataEditor editor;
        if (!editor.load(_aidl_return->metadata)) return status;

        SamsungCameraInfo infoCopy = cacheInfo(editor);
        stripSystemCameraCapability(editor);
        addSamsungRemosaicJpegSizes(editor, mTags.pictureStreamConfigs);
        addSamsungHighFpsVideoRanges(editor, infoCopy);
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
        SamsungCameraInfo infoCopy = ensureInfoInitialized();
        std::shared_ptr<ICameraDeviceSession> realSession;
        ScopedAStatus status = mReal->open(callback, &realSession);
        if (!status.isOk() || realSession == nullptr) return status;

        SpAIBinder ext = getBinderExtension(realSession->asBinder().get());
        *_aidl_return = ndk::SharedRefBase::make<ProxyCameraDeviceSession>(
                std::move(realSession), mTags, infoCopy, std::move(ext));
        return ScopedAStatus::ok();
    }

    ScopedAStatus openInjectionSession(
            const std::shared_ptr<ICameraDeviceCallback>& callback,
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

protected:
    SpAIBinder createBinder() override {
        SpAIBinder binder = BnCameraDevice::createBinder();
        if (binder.get() != nullptr && mExt.get() != nullptr) {
            AIBinder_setExtension(binder.get(), mExt.get());
        }
        return binder;
    }

private:
    SamsungCameraInfo cacheInfo(const MetadataEditor& editor) {
        std::lock_guard<std::mutex> lock(mInfoLock);
        if (!mInfo.initialized) {
            mInfo = parseCameraInfo(editor, mTags);
        }
        return mInfo;
    }

    SamsungCameraInfo ensureInfoInitialized() {
        {
            std::lock_guard<std::mutex> lock(mInfoLock);
            if (mInfo.initialized) return mInfo;
        }
        CameraMetadata raw;
        if (mReal->getCameraCharacteristics(&raw).isOk()) {
            MetadataEditor editor;
            if (editor.load(raw.metadata)) {
                return cacheInfo(editor);
            }
        }
        std::lock_guard<std::mutex> lock(mInfoLock);
        return mInfo;
    }

    StreamConfiguration prepareProbeConfig(const StreamConfiguration& src) {
        SamsungCameraInfo infoCopy = ensureInfoInitialized();
        StreamConfiguration cfg = src;
        int64_t maxOutputArea = 0;
        for (const auto& s : cfg.streams) {
            if (s.streamType == StreamType::OUTPUT) {
                maxOutputArea = std::max(maxOutputArea,
                                         static_cast<int64_t>(s.width) * s.height);
            }
        }
        sanitizeSessionParams(cfg.sessionParams.metadata, infoCopy, mTags.cameraClient,
                              maxOutputArea);
        return cfg;
    }

    std::shared_ptr<ICameraDevice> mReal;
    SamsungVendorTags mTags;
    SpAIBinder mExt;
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
            AParcel* rawOut = nullptr;
            if (AIBinder_prepareTransaction(mSehExt.get(), &in) == STATUS_OK &&
                AIBinder_transact(mSehExt.get(), FIRST_CALL_TRANSACTION, &in, &rawOut, 0) ==
                        STATUS_OK) {
                ScopedAParcel out(rawOut);
                ScopedAStatus txStatus;
                std::vector<std::string> allDevices;
                if (out != nullptr &&
                    AParcel_readStatusHeader(out.get(), txStatus.getR()) == STATUS_OK &&
                    txStatus.isOk() &&
                    ::ndk::AParcel_readData(out.get(), &allDevices) == STATUS_OK &&
                    !allDevices.empty()) {
                    *_aidl_return = std::move(allDevices);
                    return ScopedAStatus::ok();
                }
            }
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
        SpAIBinder ext = getBinderExtension(realDevice->asBinder().get());
        *_aidl_return = ndk::SharedRefBase::make<ProxyCameraDevice>(std::move(realDevice),
                                                                    tagsCopy, std::move(ext));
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

protected:
    SpAIBinder createBinder() override {
        SpAIBinder binder = BnCameraProvider::createBinder();
        if (binder.get() != nullptr && mSehExt.get() != nullptr) {
            AIBinder_setExtension(binder.get(), mSehExt.get());
        }
        return binder;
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

    SpAIBinder sehExt = getBinderExtension(binder);

    AIBinder_incStrong(binder);
    auto realProvider = ICameraProvider::fromBinder(SpAIBinder(binder));
    if (realProvider == nullptr) {
        ALOGE("failed to wrap ICameraProvider for %s", instance);
        return realAddService(binder, instance);
    }

    auto proxy = ndk::SharedRefBase::make<ProxyCameraProvider>(std::move(realProvider),
                                                               std::move(sehExt));
    SpAIBinder proxyBinder = proxy->asBinder();
    const binder_status_t res = realAddService(proxyBinder.get(), instance);
    if (res == STATUS_OK) {
        std::lock_guard<std::mutex> lock(gProvidersLock);
        gProviders.push_back(std::move(proxy));
        ALOGI("registered AIDL camera provider shim for %s", instance);
    }
    return res;
}
