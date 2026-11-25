#pragma once

#include "common.hpp"

namespace calib {
struct Device {
  unsigned index;
  std::string model;
  std::string serial;
};

class HikCamera {
 public:
  static std::vector<Device> devices();
  HikCamera(const Config& config, int index);
  ~HikCamera();
  HikCamera(const HikCamera&) = delete;
  HikCamera& operator=(const HikCamera&) = delete;
  bool read(cv::Mat& image);
  const Device& device() const { return device_; }

 private:
  void* handle_ = nullptr;
  bool opened_ = false;
  bool grabbing_ = false;
  Device device_{};
  void close() noexcept;
};
}  // namespace calib
