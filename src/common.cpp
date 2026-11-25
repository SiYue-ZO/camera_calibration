#include "common.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdlib>
#include <fstream>
#include <iomanip>
#include <stdexcept>

namespace calib {
Config load_config(const fs::path& path) {
  cv::FileStorage file(path.string(), cv::FileStorage::READ);
  if (!file.isOpened()) throw std::runtime_error("Cannot read config: " + path.string());
  Config c;
  const char* required[] = {"pattern_cols", "pattern_rows", "center_distance_mm",
                            "circle_diameter_mm", "exposure_ms", "gain_db", "frame_rate",
                            "camera_serial", "min_views", "fix_k3"};
  for (auto key : required)
    if (file[key].isNone()) throw std::runtime_error(std::string("Missing config key: ") + key);
  file["pattern_cols"] >> c.cols;
  file["pattern_rows"] >> c.rows;
  file["center_distance_mm"] >> c.spacing_mm;
  file["circle_diameter_mm"] >> c.diameter_mm;
  file["exposure_ms"] >> c.exposure_ms;
  file["gain_db"] >> c.gain_db;
  file["frame_rate"] >> c.frame_rate;
  file["camera_serial"] >> c.serial;
  file["min_views"] >> c.min_views;
  // OpenCV JSON represents JSON booleans as the strings "true" and "false".
  auto fix = file["fix_k3"];
  if (fix.isString()) {
    auto value = static_cast<std::string>(fix);
    if (value != "true" && value != "false") throw std::runtime_error("fix_k3 must be boolean");
    c.fix_k3 = value == "true";
  } else {
    int value = static_cast<int>(fix);
    if (value != 0 && value != 1) throw std::runtime_error("fix_k3 must be boolean");
    c.fix_k3 = value != 0;
  }
  if (c.cols < 3 || c.rows < 3 || c.cols > 100 || c.rows > 100 ||
      !std::isfinite(c.spacing_mm) || !std::isfinite(c.diameter_mm) ||
      c.spacing_mm <= 0 || c.diameter_mm <= 0 || c.diameter_mm >= c.spacing_mm ||
      !std::isfinite(c.exposure_ms) || c.exposure_ms <= 0 ||
      !std::isfinite(c.gain_db) || c.gain_db < 0 ||
      !std::isfinite(c.frame_rate) || c.frame_rate <= 0 || c.min_views < 3)
    throw std::runtime_error("Invalid board/camera configuration (min_views must be >= 3)");
  return c;
}

std::vector<cv::Point3f> object_points(const Config& c) {
  std::vector<cv::Point3f> points;
  for (int row = 0; row < c.rows; ++row)
    for (int col = 0; col < c.cols; ++col)
      points.emplace_back(col * c.spacing_mm, row * c.spacing_mm, 0);
  return points;
}

bool detect(const cv::Mat& image, const Config& c, std::vector<cv::Point2f>& centers) {
  cv::Mat gray;
  if (image.channels() == 1) gray = image;
  else cv::cvtColor(image, gray, cv::COLOR_BGR2GRAY);
  cv::SimpleBlobDetector::Params p;
  p.minThreshold = 10;
  p.maxThreshold = 240;
  p.thresholdStep = 10;
  p.filterByColor = true;
  p.blobColor = 0;
  p.filterByArea = true;
  p.minArea = 12;
  p.maxArea = static_cast<float>(gray.total() * 0.05);
  p.filterByCircularity = false;  // Tilted circles are ellipses.
  p.filterByInertia = true;
  p.minInertiaRatio = 0.05f;
  p.filterByConvexity = true;
  p.minConvexity = 0.8f;
  auto detector = cv::SimpleBlobDetector::create(p);
  centers.clear();
  return cv::findCirclesGrid(gray, c.pattern(), centers, cv::CALIB_CB_SYMMETRIC_GRID, detector);
}

std::vector<fs::path> image_files(const fs::path& directory) {
  if (!fs::is_directory(directory))
    throw std::runtime_error("Input directory does not exist: " + directory.string());
  std::vector<fs::path> files;
  for (const auto& entry : fs::directory_iterator(directory)) {
    if (!entry.is_regular_file()) continue;
    auto ext = entry.path().extension().string();
    std::transform(ext.begin(), ext.end(), ext.begin(), [](unsigned char ch) { return std::tolower(ch); });
    if (ext == ".png" || ext == ".jpg" || ext == ".jpeg" || ext == ".bmp" ||
        ext == ".tif" || ext == ".tiff" || ext == ".pgm")
      files.push_back(entry.path());
  }
  std::sort(files.begin(), files.end());
  return files;
}

cv::Mat fit_display(const cv::Mat& image) {
  double scale = std::min({1.0, 1200.0 / image.cols, 800.0 / image.rows});
  cv::Mat display;
  cv::resize(image, display, {}, scale, scale, cv::INTER_AREA);
  return display;
}

void ensure_gui() {
#ifdef __linux__
  if (!std::getenv("DISPLAY") && !std::getenv("WAYLAND_DISPLAY"))
    throw std::runtime_error("No graphical display. Use a desktop for capture/preview; "
                             "offline calibrate works without --show.");
#endif
}

namespace {
void sequence(std::ostream& out, const std::string& key, const cv::Mat& data) {
  out << key << ": [";
  cv::Mat flat = data.reshape(1, 1);
  for (int i = 0; i < flat.cols; ++i) {
    if (i) out << ", ";
    out << flat.at<double>(0, i);
  }
  out << "]\n";
}
std::string yaml_quote(const std::string& text) {
  std::string result = "\"";
  for (unsigned char ch : text) {
    if (ch == '\\' || ch == '"') result += '\\';
    if (ch == '\n') result += "\\n";
    else if (ch == '\r') result += "\\r";
    else if (ch == '\t') result += "\\t";
    else if (ch < 32) throw std::runtime_error("Unsupported control character in image filename");
    else result += static_cast<char>(ch);
  }
  return result + '"';
}
}  // namespace

void write_result(const fs::path& output, const Config& c, cv::Size size,
                  const cv::Mat& matrix, const cv::Mat& distortion, double rms, double mean,
                  const std::vector<fs::path>& files, const std::vector<double>& per_view,
                  const std::vector<cv::Mat>& rvecs, const std::vector<cv::Mat>& tvecs) {
  if (!output.parent_path().empty()) fs::create_directories(output.parent_path());
  std::ofstream out(output);
  if (!out) throw std::runtime_error("Cannot write result: " + output.string());
  // Plain YAML sequences are directly compatible with sp_vision_25/yaml-cpp.
  out << std::setprecision(17)
      << "# Camera intrinsics; matrix is row-major. PnP translations below are in mm.\n"
      << "image_width: " << size.width << "\nimage_height: " << size.height
      << "\npattern_cols: " << c.cols << "\npattern_rows: " << c.rows
      << "\ncenter_distance_mm: " << c.spacing_mm
      << "\ncircle_diameter_mm: " << c.diameter_mm
      << "\nfix_k3: " << (c.fix_k3 ? "true" : "false")
      << "\nvalid_views: " << files.size()
      << "\nrms_reprojection_error_px: " << rms
      << "\nmean_reprojection_error_px: " << mean << '\n';
  sequence(out, "camera_matrix", matrix);
  sequence(out, "distort_coeffs", distortion);
  out << "views:\n";
  for (size_t i = 0; i < files.size(); ++i) {
    out << "  - image: " << yaml_quote(fs::absolute(files[i]).string())
        << "\n    rms_px: " << per_view[i] << '\n';
    sequence(out, "    rvec", rvecs[i]);
    sequence(out, "    tvec_mm", tvecs[i]);
  }
  out.close();
  if (!out) throw std::runtime_error("Failed writing result: " + output.string());
}

void load_result(const fs::path& path, cv::Mat& matrix, cv::Mat& distortion, cv::Size& size) {
  // OpenCV's YAML parser needs a header; leave the on-disk output as ordinary YAML.
  std::ifstream in(path);
  if (!in) throw std::runtime_error("Cannot read result: " + path.string());
  std::string content((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
  if (content.rfind("%YAML", 0) != 0) content = "%YAML:1.0\n---\n" + content;
  cv::FileStorage file(content, cv::FileStorage::READ | cv::FileStorage::MEMORY);
  std::vector<double> k, d;
  file["camera_matrix"] >> k;
  file["distort_coeffs"] >> d;
  file["image_width"] >> size.width;
  file["image_height"] >> size.height;
  if (k.size() != 9 || d.size() != 5 || size.width <= 0 || size.height <= 0 ||
      !std::all_of(k.begin(), k.end(), [](double v) { return std::isfinite(v); }) ||
      !std::all_of(d.begin(), d.end(), [](double v) { return std::isfinite(v); }) ||
      k[0] <= 0 || k[4] <= 0 || std::abs(k[8] - 1) > 1e-9)
    throw std::runtime_error("Invalid calibration result");
  matrix = cv::Mat(k).reshape(1, 3).clone();
  distortion = cv::Mat(d).reshape(1, 1).clone();
}
}  // namespace calib
