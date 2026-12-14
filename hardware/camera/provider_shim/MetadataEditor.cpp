//
// SPDX-FileCopyrightText: 2026 Langsdorff
// SPDX-License-Identifier: Apache-2.0
//

#include "MetadataEditor.h"

#include <algorithm>
#include <cstring>

namespace samsung_camera_shim {

MetadataEditor::~MetadataEditor() {
    reset();
}

bool MetadataEditor::load(const std::vector<uint8_t>& bytes) {
    reset();
    if (bytes.empty()) return false;

    const auto* raw = reinterpret_cast<const camera_metadata_t*>(bytes.data());
    size_t expectedSize = bytes.size();
    if (validate_camera_metadata_structure(raw, &expectedSize) != 0) {
        return false;
    }

    mMeta = clone_camera_metadata(raw);
    return mMeta != nullptr;
}

bool MetadataEditor::loadOrCreate(const std::vector<uint8_t>& bytes) {
    if (bytes.empty()) {
        reset();
        mMeta = allocate_camera_metadata(4, 64);
        return mMeta != nullptr;
    }
    return load(bytes);
}

std::vector<uint8_t> MetadataEditor::toBytes() const {
    if (mMeta == nullptr || get_camera_metadata_entry_count(mMeta) == 0) {
        return {};
    }

    sort_camera_metadata(mMeta);

    const size_t compactSize = get_camera_metadata_compact_size(mMeta);
    std::vector<uint8_t> out(compactSize);
    if (copy_camera_metadata(out.data(), out.size(), mMeta) != nullptr) {
        return out;
    }

    const size_t size = get_camera_metadata_size(mMeta);
    const auto* p = reinterpret_cast<const uint8_t*>(mMeta);
    return std::vector<uint8_t>(p, p + size);
}

bool MetadataEditor::find(uint32_t tag, camera_metadata_ro_entry_t* entry) const {
    if (mMeta == nullptr) return false;
    return find_camera_metadata_ro_entry(mMeta, tag, entry) == 0;
}

bool MetadataEditor::updateOrAdd(uint32_t tag, const void* data, size_t count, size_t elemSize) {
    if (mMeta == nullptr) return false;
    camera_metadata_entry_t entry{};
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

bool MetadataEditor::erase(uint32_t tag) {
    if (mMeta == nullptr) return false;
    camera_metadata_entry_t entry{};
    if (find_camera_metadata_entry(mMeta, tag, &entry) != 0) return false;
    return delete_camera_metadata_entry(mMeta, entry.index) == 0;
}

void MetadataEditor::reset() {
    if (mMeta != nullptr) {
        free_camera_metadata(mMeta);
        mMeta = nullptr;
    }
}

bool MetadataEditor::ensureCapacity(size_t extraEntries, size_t extraData) {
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

}  // namespace samsung_camera_shim
