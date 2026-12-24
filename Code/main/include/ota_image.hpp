#pragma once

#include <cstddef>
#include <cstdint>
#include <cstring>

class OtaImage
{
public:
    static constexpr size_t kPrefixSize = 62;

    OtaImage(uint16_t manufacturer, uint16_t image_type, uint32_t version,
             uint32_t total_size, uint32_t partition_size)
        : manufacturer_(manufacturer), image_type_(image_type), version_(version),
          total_size_(total_size), partition_size_(partition_size)
    {
    }

    bool consume(uint32_t offset, const uint8_t *data, size_t size,
                 const uint8_t *&payload, size_t &payload_size)
    {
        payload = nullptr;
        payload_size = 0;
        if (failed_ || data == nullptr || size == 0 || offset != received_ ||
            received_ > total_size_ || size > total_size_ - received_)
        {
            failed_ = true;
            return false;
        }

        if (received_ < kPrefixSize)
        {
            const size_t remaining = kPrefixSize - received_;
            const size_t count = size < remaining ? size : remaining;
            std::memcpy(prefix_ + received_, data, count);
            received_ += count;
            data += count;
            size -= count;
            if (received_ == kPrefixSize && !validPrefix())
            {
                failed_ = true;
                return false;
            }
        }

        if (size != 0)
        {
            payload = data;
            payload_size = size;
            received_ += size;
        }
        return true;
    }

    bool complete() const
    {
        return !failed_ && received_ == total_size_ && received_ > kPrefixSize;
    }

private:
    uint16_t read16(size_t offset) const
    {
        return static_cast<uint16_t>(prefix_[offset]) |
               (static_cast<uint16_t>(prefix_[offset + 1]) << 8);
    }

    uint32_t read32(size_t offset) const
    {
        return static_cast<uint32_t>(read16(offset)) |
               (static_cast<uint32_t>(read16(offset + 2)) << 16);
    }

    bool validPrefix() const
    {
        return read32(0) == 0x0BEEF11E && read16(4) == 0x0100 &&
               read16(6) == 56 && read16(8) == 0 &&
               read16(10) == manufacturer_ && read16(12) == image_type_ &&
               read32(14) == version_ && read32(52) == total_size_ &&
               read16(56) == 0 && total_size_ > kPrefixSize &&
               read32(58) == total_size_ - kPrefixSize &&
               read32(58) <= partition_size_;
    }

    uint16_t manufacturer_;
    uint16_t image_type_;
    uint32_t version_;
    uint32_t total_size_;
    uint32_t partition_size_;
    uint32_t received_ = 0;
    uint8_t prefix_[kPrefixSize]{};
    bool failed_ = false;
};
