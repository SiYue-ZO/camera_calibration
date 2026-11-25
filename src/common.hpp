#pragma once

#include <filesystem>
#include <opencv2/opencv.hpp>
#include <string>
#include <vector>

namespace calib {
namespace fs = std::filesystem;

struct Config {
  int cols = 10;
  int rows = 7;
  double spacing_mm = 25;
  double diameter_mm = 12;
  double exposure_ms = 3;
  double gain_db = 10;
  double frame_rate = 30;
  std::string serial;
  int min_views = 12;
  bool fix_k3 = true;
  cv::Size pattern() const { return {cols, rows}; }
};

Config load_config(const fs::path& path);
std::vector<cv::Point3f> object_points(const Config& config);
bool detect(const cv::Mat& image, const Config& config, std::vector<cv::Point2f>& centers);
std::vector<fs::path> image_files(const fs::path& directory);
cv::Mat fit_display(const cv::Mat& image);
void ensure_gui();
void write_result(const fs::path& output, const Config& config, cv::Size size,
                  const cv::Mat& matrix, const cv::Mat& distortion, double rms, double mean,
                  const std::vector<fs::path>& files, const std::vector<double>& per_view,
                  const std::vector<cv::Mat>& rvecs, const std::vector<cv::Mat>& tvecs);
void load_result(const fs::path& path, cv::Mat& matrix, cv::Mat& distortion, cv::Size& size);
}  // namespace calib
