#include "hik_camera.hpp"

#include <MvCameraControl.h>

#include <iomanip>
#include <iostream>
#include <sstream>
#include <stdexcept>

namespace calib {
namespace {
void check(int code, const std::string& operation) {
  if (code == MV_OK) return;
  std::ostringstream message;
  message << operation << " failed (MVS 0x" << std::hex << static_cast<unsigned>(code)
          << "). Check the full MVS runtime, USB permissions, cable, and camera availability.";
  throw std::runtime_error(message.str());
}
Device describe(const MV_CC_DEVICE_INFO& info, unsigned index) {
  const auto& usb = info.SpecialInfo.stUsb3VInfo;
  return {index, reinterpret_cast<const char*>(usb.chModelName),
          reinterpret_cast<const char*>(usb.chSerialNumber)};
}
void reset_integer_if_present(void* handle, const char* key, int64_t value) {
  MVCC_INTVALUE_EX current{};
  if (MV_CC_GetIntValueEx(handle, key, &current) == MV_OK && current.nCurValue != value)
    check(MV_CC_SetIntValueEx(handle, key, value), std::string("Set ") + key);
}
}  // namespace

std::vector<Device> HikCamera::devices() {
  MV_CC_DEVICE_INFO_LIST list{};
  check(MV_CC_EnumDevices(MV_USB_DEVICE, &list), "Enumerate USB cameras");
  std::vector<Device> result;
  for (unsigned i = 0; i < list.nDeviceNum; ++i) result.push_back(describe(*list.pDeviceInfo[i], i));
  return result;
}

HikCamera::HikCamera(const Config& c, int index) {
  try {
    MV_CC_DEVICE_INFO_LIST list{};
    check(MV_CC_EnumDevices(MV_USB_DEVICE, &list), "Enumerate USB cameras");
    if (list.nDeviceNum == 0)
      throw std::runtime_error("No Hikrobot USB camera found. Install the full MVS SDK "
                               "(including libMvUsb3vTL.so), check USB permissions, and close MVS Viewer.");
    int selected = -1;
    if (!c.serial.empty()) {
      for (unsigned i = 0; i < list.nDeviceNum; ++i)
        if (describe(*list.pDeviceInfo[i], i).serial == c.serial) selected = static_cast<int>(i);
      if (selected < 0) throw std::runtime_error("Camera serial not found: " + c.serial);
    } else {
      if (index < 0 && list.nDeviceNum > 1)
        throw std::runtime_error("Multiple cameras found. Specify --device=N or camera_serial in config.");
      selected = index < 0 ? 0 : index;
      if (selected < 0 || static_cast<unsigned>(selected) >= list.nDeviceNum)
        throw std::runtime_error("Invalid camera index; use the list command first");
    }
    device_ = describe(*list.pDeviceInfo[selected], selected);
    check(MV_CC_CreateHandle(&handle_, list.pDeviceInfo[selected]), "Create camera handle");
    check(MV_CC_OpenDevice(handle_), "Open camera");
    opened_ = true;
    check(MV_CC_SetEnumValueByString(handle_, "TriggerMode", "Off"), "Disable trigger");
    check(MV_CC_SetEnumValueByString(handle_, "AcquisitionMode", "Continuous"), "Set continuous mode");
    check(MV_CC_SetEnumValueByString(handle_, "ExposureAuto", "Off"), "Disable auto exposure");
    check(MV_CC_SetEnumValueByString(handle_, "GainAuto", "Off"), "Disable auto gain");
    check(MV_CC_SetFloatValue(handle_, "ExposureTime", c.exposure_ms * 1000), "Set exposure (us)");
    check(MV_CC_SetFloatValue(handle_, "Gain", c.gain_db), "Set gain (dB)");
    check(MV_CC_SetBoolValue(handle_, "AcquisitionFrameRateEnable", true), "Enable frame rate control");
    check(MV_CC_SetFloatValue(handle_, "AcquisitionFrameRate", c.frame_rate), "Set frame rate");

    reset_integer_if_present(handle_, "BinningHorizontal", 1);
    reset_integer_if_present(handle_, "BinningVertical", 1);
    reset_integer_if_present(handle_, "DecimationHorizontal", 1);
    reset_integer_if_present(handle_, "DecimationVertical", 1);
    reset_integer_if_present(handle_, "OffsetX", 0);
    reset_integer_if_present(handle_, "OffsetY", 0);
    for (const char* key : {"ReverseX", "ReverseY"}) {
      bool value = false;
      if (MV_CC_GetBoolValue(handle_, key, &value) == MV_OK && value)
        check(MV_CC_SetBoolValue(handle_, key, false), std::string("Disable ") + key);
    }
    for (const char* key : {"Width", "Height"}) {
      MVCC_INTVALUE_EX value{};
      check(MV_CC_GetIntValueEx(handle_, key, &value), std::string("Read ") + key);
      check(MV_CC_SetIntValueEx(handle_, key, value.nMax), std::string("Set full-resolution ") + key);
    }

    check(MV_CC_SetImageNodeNum(handle_, 2), "Set image buffers");
    check(MV_CC_StartGrabbing(handle_), "Start grabbing");
    grabbing_ = true;
    std::cout << "Camera: " << device_.model << ", serial=" << device_.serial
              << ", exposure=" << c.exposure_ms << " ms, gain=" << c.gain_db << " dB\n";
  } catch (...) {
    close();
    throw;
  }
}

HikCamera::~HikCamera() { close(); }

void HikCamera::close() noexcept {
  if (handle_) {
    if (grabbing_) MV_CC_StopGrabbing(handle_);
    if (opened_) MV_CC_CloseDevice(handle_);
    MV_CC_DestroyHandle(handle_);
  }
  handle_ = nullptr;
  opened_ = grabbing_ = false;
}

bool HikCamera::read(cv::Mat& image) {
  MV_FRAME_OUT frame{};
  int code = MV_CC_GetImageBuffer(handle_, &frame, 1000);
  if (static_cast<unsigned>(code) == MV_E_NODATA) return false;
  check(code, "Get image buffer");
  struct BufferGuard {
    void* handle;
    MV_FRAME_OUT* frame;
    ~BufferGuard() { MV_CC_FreeImageBuffer(handle, frame); }
  } guard{handle_, &frame};
  const auto& info = frame.stFrameInfo;
  if (info.nWidth == 0 || info.nHeight == 0) throw std::runtime_error("Camera returned an empty frame");
  image.create(info.nHeight, info.nWidth, CV_8UC3);
  MV_CC_PIXEL_CONVERT_PARAM_EX conversion{};
  conversion.nWidth = info.nWidth;
  conversion.nHeight = info.nHeight;
  conversion.enSrcPixelType = info.enPixelType;
  conversion.pSrcData = frame.pBufAddr;
  conversion.nSrcDataLen = info.nFrameLen;
  conversion.enDstPixelType = PixelType_Gvsp_BGR8_Packed;
  conversion.pDstBuffer = image.data;
  conversion.nDstBufferSize = static_cast<unsigned>(image.total() * image.elemSize());
  check(MV_CC_ConvertPixelTypeEx(handle_, &conversion), "Convert camera pixels to BGR8");
  return true;
}
}  // namespace calib
