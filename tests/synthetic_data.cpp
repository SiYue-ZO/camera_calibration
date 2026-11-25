#include "common.hpp"

#include <cmath>
#include <iostream>
#include <stdexcept>

namespace {
const cv::Size image_size(1440, 1080);
const cv::Mat matrix = (cv::Mat_<double>(3, 3) << 1800, 0, 720, 0, 1805, 540, 0, 0, 1);
const cv::Mat distortion = (cv::Mat_<double>(1, 5) << -0.08, 0.02, 0.0005, -0.0003, 0);

void require(bool condition, const std::string& message) {
  if (!condition) throw std::runtime_error(message);
}

void generate(const calib::fs::path& directory) {
  calib::fs::create_directories(directory);
  calib::Config config;
  auto points = calib::object_points(config);
  cv::Mat scaled_matrix = matrix.clone();
  scaled_matrix.row(0) *= 2;
  scaled_matrix.row(1) *= 2;
  cv::Vec3d board_center(112.5, 75, 0);
  for (int i = 0; i < 24; ++i) {
    cv::Vec3d rotation(0.37 * std::sin(i * 1.3), 0.4 * std::cos(i * 0.9),
                       0.12 * std::sin(i * 0.7));
    cv::Matx33d R;
    cv::Rodrigues(rotation, R);
    cv::Vec3d translation = cv::Vec3d(130 * std::sin(i * 1.8), 75 * std::cos(i * 1.2),
                                     720 + (i % 4) * 55) - R * board_center;
    cv::Mat high(image_size.height * 2, image_size.width * 2, CV_8UC1, cv::Scalar(255));
    for (const auto& center : points) {
      std::vector<cv::Point3f> rim;
      for (int j = 0; j < 160; ++j) {
        double angle = 2 * CV_PI * j / 160;
        rim.emplace_back(center.x + 6 * std::cos(angle), center.y + 6 * std::sin(angle), 0);
      }
      std::vector<cv::Point2f> projected;
      cv::projectPoints(rim, rotation, translation, scaled_matrix, distortion, projected);
      std::vector<cv::Point> polygon;
      for (const auto& p : projected) polygon.emplace_back(cvRound(p.x * 16), cvRound(p.y * 16));
      cv::fillConvexPoly(high, polygon, cv::Scalar(0), cv::LINE_AA, 4);
    }
    cv::Mat image;
    cv::resize(high, image, image_size, 0, 0, cv::INTER_AREA);
    cv::GaussianBlur(image, image, {3, 3}, 0.5);
    require(cv::imwrite((directory / ("pose_" + std::to_string(i * 3 + 2) + ".png")).string(), image),
            "Failed to save synthetic image");
  }
}

void verify(const calib::fs::path& result) {
  cv::Mat estimated, d;
  cv::Size size;
  calib::load_result(result, estimated, d, size);
  require(size == image_size, "Wrong calibrated resolution");
  require(std::abs(estimated.at<double>(0, 0) / 1800 - 1) < 0.025, "fx not recovered");
  require(std::abs(estimated.at<double>(1, 1) / 1805 - 1) < 0.025, "fy not recovered");
  require(std::abs(estimated.at<double>(0, 2) - 720) < 12, "cx not recovered");
  require(std::abs(estimated.at<double>(1, 2) - 540) < 12, "cy not recovered");
  require(std::abs(d.at<double>(0, 0) + 0.08) < 0.04, "k1 not recovered");
  require(std::abs(d.at<double>(0, 4)) < 1e-12, "k3 should be fixed to zero");
  std::cout << "Recovered known intrinsics within tolerance\n";
}
}  // namespace

int main(int argc, char** argv) {
  try {
    if (argc < 3) throw std::runtime_error("Usage: synthetic_data generate DIR | verify YAML | detect PNG CONFIG | resize SRC DST");
    std::string command = argv[1];
    if (command == "generate") generate(argv[2]);
    else if (command == "verify") verify(argv[2]);
    else if (command == "detect" && argc == 4) {
      auto config = calib::load_config(argv[3]);
      auto image = cv::imread(argv[2]);
      require(!image.empty(), "Cannot read board image");
      std::vector<cv::Point2f> centers;
      require(calib::detect(image, config, centers), "Generated board was not detected");
      require(centers.size() == static_cast<size_t>(config.cols * config.rows), "Wrong circle count");
      std::cout << "Detected " << centers.size() << " generated circles\n";
    } else if (command == "resize" && argc == 4) {
      auto image = cv::imread(argv[2]);
      cv::resize(image, image, {}, 0.8, 0.8);
      require(cv::imwrite(argv[3], image), "Failed to write resized image");
    } else throw std::runtime_error("Unknown test command");
    return 0;
  } catch (const std::exception& error) {
    std::cerr << error.what() << '\n';
    return 1;
  }
}
