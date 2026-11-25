#include "common.hpp"

#ifdef HIK_ENABLE_CAMERA
#include "hik_camera.hpp"
#endif

#include <csignal>
#include <cmath>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <sstream>
#include <stdexcept>

namespace {
volatile std::sig_atomic_t interrupted = 0;
void on_signal(int) { interrupted = 1; }

const char* keys =
  "{help h usage ? | | Show help }"
  "{version | | Show build version and camera support }"
  "{@command | | list, capture, calibrate, or preview }"
  "{config c | config.json | Shared board/camera JSON config }"
  "{input i | data/images | Input image directory (calibrate), output directory (capture) }"
  "{output o | results/calibration.yaml | Calibration YAML file }"
  "{device | -1 | USB device index; default auto-selects a single camera }"
  "{show | | Display detections during offline calibration }";

int calibrate(const calib::Config& c, const calib::fs::path& directory,
              const calib::fs::path& output, bool show) {
  if (show) calib::ensure_gui();
  auto files = calib::image_files(directory);
  if (files.empty()) throw std::runtime_error("No input images found");
  auto metadata_path = directory / "capture.json";
  if (calib::fs::exists(metadata_path)) {
    cv::FileStorage metadata(metadata_path.string(), cv::FileStorage::READ);
    if (!metadata.isOpened()) throw std::runtime_error("Cannot read capture metadata");
    if (static_cast<int>(metadata["pattern_cols"]) != c.cols ||
        static_cast<int>(metadata["pattern_rows"]) != c.rows ||
        std::abs(static_cast<double>(metadata["center_distance_mm"]) - c.spacing_mm) > 1e-8 ||
        std::abs(static_cast<double>(metadata["circle_diameter_mm"]) - c.diameter_mm) > 1e-8)
      throw std::runtime_error("Board configuration differs from capture.json; use the original board settings");
  }
  if (calib::fs::is_directory(output)) throw std::runtime_error("Output must be a YAML filename");
  if (calib::fs::exists(output))
    throw std::runtime_error("Result already exists. Choose another --output or move the old file: " + output.string());

  std::vector<std::vector<cv::Point2f>> image_points;
  std::vector<std::vector<cv::Point3f>> board_points;
  std::vector<calib::fs::path> accepted;
  const auto board = calib::object_points(c);
  cv::Size size;
  for (const auto& path : files) {
    cv::Mat image = cv::imread(path.string());
    if (image.empty()) {
      std::cerr << "[unreadable] " << path << '\n';
      continue;
    }
    std::vector<cv::Point2f> centers;
    bool found = calib::detect(image, c, centers);
    if (found) {
      if (size.empty()) size = image.size();
      if (image.size() != size)
        throw std::runtime_error("Mixed image resolutions; use images from one camera mode: " + path.string());
      accepted.push_back(path);
      image_points.push_back(centers);
      board_points.push_back(board);
    }
    std::cout << (found ? "[success] " : "[no grid] ") << path << '\n';
    if (show) {
      cv::drawChessboardCorners(image, c.pattern(), centers, found);
      cv::imshow("Detection: any key=next, q=cancel", calib::fit_display(image));
      if (cv::waitKey(0) == 'q') throw std::runtime_error("Calibration cancelled");
    }
    if (interrupted) throw std::runtime_error("Calibration interrupted");
  }
  cv::destroyAllWindows();
  if (accepted.size() < static_cast<size_t>(c.min_views)) {
    std::ostringstream message;
    message << "Only " << accepted.size() << " valid views; at least " << c.min_views
            << " required. Capture clear images with the whole grid visible.";
    throw std::runtime_error(message.str());
  }
  cv::Mat matrix, distortion;
  std::vector<cv::Mat> rotations, translations;
  double rms = cv::calibrateCamera(
    board_points, image_points, size, matrix, distortion, rotations, translations,
    c.fix_k3 ? cv::CALIB_FIX_K3 : 0,
    {cv::TermCriteria::COUNT | cv::TermCriteria::EPS, 100, 1e-12});
  if (!std::isfinite(rms) || !cv::checkRange(matrix) || !cv::checkRange(distortion) ||
      matrix.at<double>(0, 0) <= 0 || matrix.at<double>(1, 1) <= 0)
    throw std::runtime_error("Calibration diverged; check board settings and pose diversity");
  double distance_sum = 0;
  size_t point_count = 0;
  std::vector<double> per_view;
  for (size_t i = 0; i < accepted.size(); ++i) {
    std::vector<cv::Point2f> projected;
    cv::projectPoints(board, rotations[i], translations[i], matrix, distortion, projected);
    double squared_sum = 0;
    for (size_t j = 0; j < projected.size(); ++j) {
      double distance = cv::norm(projected[j] - image_points[i][j]);
      distance_sum += distance;
      squared_sum += distance * distance;
      ++point_count;
    }
    per_view.push_back(std::sqrt(squared_sum / projected.size()));
    std::cout << "[view RMS " << std::fixed << std::setprecision(4) << per_view.back()
              << " px] " << accepted[i] << '\n';
  }
  double mean = distance_sum / point_count;
  calib::write_result(output, c, size, matrix, distortion, rms, mean,
                       accepted, per_view, rotations, translations);
  // Preview one undistorted image; keep the full image and original K (no crop/resize).
  cv::Mat example = cv::imread(accepted.front().string()), corrected;
  cv::undistort(example, corrected, matrix, distortion);
  auto preview_path = output.parent_path() / (output.stem().string() + "_undistorted.png");
  if (!cv::imwrite(preview_path.string(), corrected))
    throw std::runtime_error("Could not write undistorted preview");
  std::cout << "\nValid views: " << accepted.size() << '/' << files.size()
            << ", image: " << size.width << 'x' << size.height
            << "\nRMS error: " << rms << " px; mean point distance: " << mean << " px"
            << "\nK:\n" << matrix << "\nDistortion [k1,k2,p1,p2,k3]:\n" << distortion
            << "\nSaved: " << output << "\nPreview: " << preview_path << '\n';
  if (rms > 0.5)
    std::cout << "Review the per-view errors and retake blurry/poorly detected views. "
                 "A low RMS alone does not establish calibration accuracy.\n";
  return 0;
}

#ifdef HIK_ENABLE_CAMERA
int camera_loop(const calib::Config& c, int index, const calib::fs::path& directory,
                const calib::fs::path& result, bool preview) {
  calib::ensure_gui();
  cv::Mat matrix, distortion, map_x, map_y;
  cv::Size calibrated_size;
  if (preview) calib::load_result(result, matrix, distortion, calibrated_size);
  // A new directory per capture prevents mixing cameras/configurations or overwriting images.
  if (!preview) {
    if (calib::fs::exists(directory) && !calib::fs::is_empty(directory))
      throw std::runtime_error("Capture directory must be empty. Choose --input=data/session02, for example.");
    calib::fs::create_directories(directory);
  }
  calib::HikCamera camera(c, index);
  int count = 0, timeouts = 0;
  cv::Size capture_size;
  std::ofstream manifest;
  if (!preview) {
    cv::FileStorage settings((directory / "capture.json").string(), cv::FileStorage::WRITE);
    if (!settings.isOpened()) throw std::runtime_error("Cannot write capture metadata");
    settings << "camera_model" << camera.device().model << "camera_serial" << camera.device().serial
             << "pattern_cols" << c.cols << "pattern_rows" << c.rows
             << "center_distance_mm" << c.spacing_mm << "circle_diameter_mm" << c.diameter_mm
             << "exposure_ms" << c.exposure_ms << "gain_db" << c.gain_db << "frame_rate" << c.frame_rate;
    manifest.open(directory / "images.csv");
    if (!manifest) throw std::runtime_error("Cannot write image manifest");
    manifest << "image,width,height\n";
  }
  const std::string window = preview ? "Undistortion: left=raw, right=corrected; q=quit"
                                     : "Capture: s=save valid grid, q=quit";
  cv::namedWindow(window, cv::WINDOW_AUTOSIZE);
  std::cout << (preview ? "Compare straight lines in the raw and undistorted views.\n"
                         : "Move/tilt the board. Press s only when the whole grid is detected.\n");
  while (!interrupted) {
    cv::Mat image;
    if (!camera.read(image)) {
      std::cerr << "Image timeout " << ++timeouts << "/5\n";
      if (timeouts >= 5) throw std::runtime_error("No frames for 5 seconds; check camera connection");
      int key = cv::waitKey(1);
      if (key == 'q' || key == 27) break;
      continue;
    }
    timeouts = 0;
    if (capture_size.empty()) {
      capture_size = image.size();
      std::cout << "Full-resolution frame: " << image.cols << 'x' << image.rows << '\n';
    } else if (image.size() != capture_size) {
      throw std::runtime_error("Camera resolution changed during capture");
    }
    cv::Mat drawing;
    std::vector<cv::Point2f> centers;
    bool found = false;
    if (preview) {
      if (image.size() != calibrated_size)
        throw std::runtime_error("Live resolution differs from the calibration resolution");
      if (map_x.empty())
        cv::initUndistortRectifyMap(matrix, distortion, cv::Mat(), matrix, image.size(), CV_32FC1, map_x, map_y);
      cv::Mat corrected;
      cv::remap(image, corrected, map_x, map_y, cv::INTER_LINEAR);
      cv::hconcat(image, corrected, drawing);
    } else {
      found = calib::detect(image, c, centers);
      drawing = image.clone();
      cv::drawChessboardCorners(drawing, c.pattern(), centers, found);
    }
    auto display = calib::fit_display(drawing);
    if (!preview) {
      std::ostringstream text;
      text << "Grid: " << (found ? "OK" : "NOT FOUND") << " | saved: " << count
           << " | " << image.cols << 'x' << image.rows << " | s:save q:quit";
      cv::putText(display, text.str(), {15, 25}, cv::FONT_HERSHEY_SIMPLEX, 0.6,
                  found ? cv::Scalar(0, 180, 0) : cv::Scalar(0, 0, 255), 2);
    }
    cv::imshow(window, display);
    int key = cv::waitKey(1);
    if (key == 'q' || key == 27 || cv::getWindowProperty(window, cv::WND_PROP_VISIBLE) < 1) break;
    if (!preview && key == 's') {
      if (!found) {
        std::cout << "Not saved: full circle grid was not detected.\n";
        continue;
      }
      std::ostringstream name;
      name << std::setfill('0') << std::setw(4) << ++count << ".png";
      auto path = directory / name.str();
      if (calib::fs::exists(path)) throw std::runtime_error("Refusing to overwrite " + path.string());
      if (!cv::imwrite(path.string(), image)) throw std::runtime_error("Cannot save image: " + path.string());
      manifest << name.str() << ',' << image.cols << ',' << image.rows << '\n';
      manifest.flush();
      if (!manifest) throw std::runtime_error("Cannot update image manifest");
      std::cout << "Saved original frame: " << path << '\n';
    }
  }
  cv::destroyAllWindows();
  if (!preview) std::cout << "Saved " << count << " images to " << directory << '\n';
  return 0;
}
#endif
}  // namespace

int main(int argc, char** argv) {
  try {
    std::signal(SIGINT, on_signal);
    std::signal(SIGTERM, on_signal);
    cv::CommandLineParser cli(argc, argv, keys);
    cli.about("Standalone Hikrobot USB camera intrinsic calibration (symmetric circles)");
    if (cli.has("version")) {
      std::cout << "hik_calibration " << HIK_CALIBRATION_VERSION
#ifdef HIK_ENABLE_CAMERA
                << " (Hikrobot camera support enabled)\n";
#else
                << " (offline only)\n";
#endif
      return 0;
    }
    if (argc == 1 || cli.has("help")) {
      cli.printMessage();
      return 0;
    }
    auto command = cli.get<std::string>(0);
    auto config_path = cli.get<std::string>("config");
    auto input = cli.get<std::string>("input");
    auto output = cli.get<std::string>("output");
    [[maybe_unused]] int device = cli.get<int>("device");
    bool show = cli.has("show");
    if (!cli.check()) {
      cli.printErrors();
      return 2;
    }
    if (command == "list") {
#ifdef HIK_ENABLE_CAMERA
      auto devices = calib::HikCamera::devices();
      for (const auto& d : devices)
        std::cout << '[' << d.index << "] " << d.model << " serial=" << d.serial << '\n';
      if (devices.empty()) {
        std::cerr << "No USB camera found. Check the full MVS runtime (libMvUsb3vTL.so), "
                     "USB connection/permissions, and MVS Viewer device discovery.\n";
        return 1;
      }
      return 0;
#else
      throw std::runtime_error("Camera support is disabled. Rebuild with HIK_ENABLE_CAMERA=ON and the MVS SDK.");
#endif
    }
    auto config = calib::load_config(config_path);
    if (command == "calibrate") return calibrate(config, input, output, show);
    if (command == "capture" || command == "preview") {
#ifdef HIK_ENABLE_CAMERA
      return camera_loop(config, device, input, output, command == "preview");
#else
      throw std::runtime_error("Camera support is disabled. Rebuild with HIK_ENABLE_CAMERA=ON and the MVS SDK.");
#endif
    }
    throw std::runtime_error("Unknown command. Use list, capture, calibrate, or preview.");
  } catch (const std::exception& error) {
    std::cerr << "Error: " << error.what() << '\n';
    return 1;
  }
}
