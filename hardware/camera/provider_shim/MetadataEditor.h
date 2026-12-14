//
// SPDX-FileCopyrightText: 2026 Langsdorff
// SPDX-License-Identifier: Apache-2.0
//

#pragma once

#include <system/camera_metadata.h>

#include <cstddef>
#include <cstdint>
#include <vector>

namespace samsung_camera_shim {

class MetadataEditor {
public:
    MetadataEditor() = default;
    ~MetadataEditor();

    MetadataEditor(const MetadataEditor&) = delete;
    MetadataEditor& operator=(const MetadataEditor&) = delete;

    bool load(const std::vector<uint8_t>& bytes);
    bool loadOrCreate(const std::vector<uint8_t>& bytes);
    std::vector<uint8_t> toBytes() const;

    bool find(uint32_t tag, camera_metadata_ro_entry_t* entry) const;
    bool updateOrAdd(uint32_t tag, const void* data, size_t count, size_t elemSize);
    bool erase(uint32_t tag);

private:
    void reset();
    bool ensureCapacity(size_t extraEntries, size_t extraData);

    camera_metadata_t* mMeta = nullptr;
};

}  // namespace samsung_camera_shim
