#include "config.hpp"

#include <gtest/gtest.h>

#include <cstdio>
#include <fstream>
#include <string>
#include <vector>

namespace {

// Writes YAML content to a unique temp file per test and removes it on teardown.
class ConfigTest : public ::testing::Test {
protected:
    std::string write_temp(const std::string& content) {
        const std::string path = ::testing::TempDir() + "trk003_" +
            ::testing::UnitTest::GetInstance()->current_test_info()->name() + ".yaml";
        std::ofstream(path) << content;
        temp_paths_.push_back(path);
        return path;
    }

    void TearDown() override {
        for (const std::string& path : temp_paths_) {
            std::remove(path.c_str());
        }
    }

private:
    std::vector<std::string> temp_paths_;
};

constexpr const char* kValidYaml = R"(
camera:
  device_id: 0
  target_fps: 60
  width: 640
  height: 480
  exposure_us: 5000
pipeline:
  ring_buffer_capacity: 4
  capture_cpu_core: 2
  capture_thread_priority: 80
frame_quality:
  underexposed_threshold: 20
  overexposed_threshold: 240
  blur_threshold: 100
laser:
  modulation_frequency_hz: 15.0
  modulation_duty_cycle: 0.5
  psd_power_min: 2500.0
  psd_purity_min: 0.5
  min_cluster_size_px: 4
  max_cluster_size_px: 6000
  grace_period_cycles: 2
safe_for_control:
  age_max_ms: 50
  laser_settled_speed_m_per_s: 0.05
  alignment_tolerance_m: 0.02
  min_unsafe_dwell_ms: 200
  frame_stale_ms: 100
ball:
  radius_m: 0.03
  expected_radius_px_min: 10
  expected_radius_px_max: 80
  min_circularity: 0.7
  detection_blur_kernel: 5
  brightness_threshold: 200
zmq:
  bind_address: "tcp://*:5556"
track:
  confirm_threshold: 3
  predict_timeout_ms: 50
  occlude_timeout_ms: 200
  retire_timeout_ms: 1000
  max_predict_duration_ms: 100
gating:
  max_distance_px: 50
coordinate:
  pixel_uncertainty_stddev_px: 1.0
  condition_number_max: 1000
  floor_aoi_x_min_m: -1.0
  floor_aoi_x_max_m: 5.0
  floor_aoi_y_min_m: -1.0
  floor_aoi_y_max_m: 5.0
calibration:
  intrinsics_path: "config/intrinsics.json"
  extrinsics_path: "config/extrinsics.json"
  aruco_dictionary: "4X4_50"
  marker_ids: [0, 1]
  charuco:
    squares_x: 5
    squares_y: 7
    square_length_m: 0.025
    marker_length_m: 0.020
logging:
  level: warn
  output_dir: "/tmp/tracking_core/"
  max_file_size_mb: 10
)";

TEST_F(ConfigTest, LoadsValidConfig) {
    const tracking::Config cfg = tracking::Config::load(write_temp(kValidYaml));

    EXPECT_EQ(cfg.ball.expected_radius_px_min, 10);
    EXPECT_EQ(cfg.ball.expected_radius_px_max, 80);
    EXPECT_DOUBLE_EQ(cfg.ball.min_circularity, 0.7);
    EXPECT_EQ(cfg.ball.detection_blur_kernel, 5);
    EXPECT_EQ(cfg.ball.brightness_threshold, 200);
    EXPECT_EQ(cfg.camera.device_id, 0);
    EXPECT_EQ(cfg.camera.target_fps, 60);
    EXPECT_EQ(cfg.camera.width, 640);
    EXPECT_EQ(cfg.camera.height, 480);
    EXPECT_EQ(cfg.pipeline.ring_buffer_capacity, 4);
    EXPECT_EQ(cfg.camera.exposure_us, 5000);
    EXPECT_EQ(cfg.pipeline.capture_cpu_core, 2);
    EXPECT_EQ(cfg.pipeline.capture_thread_priority, 80);
    EXPECT_DOUBLE_EQ(cfg.frame_quality.underexposed_threshold, 20.0);
    EXPECT_DOUBLE_EQ(cfg.frame_quality.overexposed_threshold, 240.0);
    EXPECT_DOUBLE_EQ(cfg.frame_quality.blur_threshold, 100.0);
    EXPECT_DOUBLE_EQ(cfg.laser.modulation_frequency_hz, 15.0);
    EXPECT_DOUBLE_EQ(cfg.laser.modulation_duty_cycle, 0.5);
    EXPECT_DOUBLE_EQ(cfg.laser.psd_power_min, 2500.0);
    EXPECT_DOUBLE_EQ(cfg.laser.psd_purity_min, 0.5);
    EXPECT_EQ(cfg.laser.min_cluster_size_px, 4);
    EXPECT_EQ(cfg.laser.max_cluster_size_px, 6000);
    EXPECT_EQ(cfg.laser.grace_period_cycles, 2);
    EXPECT_DOUBLE_EQ(cfg.safe_for_control.age_max_ms, 50.0);
    EXPECT_DOUBLE_EQ(cfg.safe_for_control.laser_settled_speed_m_per_s, 0.05);
    EXPECT_DOUBLE_EQ(cfg.safe_for_control.alignment_tolerance_m, 0.02);
    EXPECT_DOUBLE_EQ(cfg.safe_for_control.frame_stale_ms, 100.0);
    EXPECT_DOUBLE_EQ(cfg.ball.radius_m, 0.03);
    EXPECT_EQ(cfg.zmq.bind_address, "tcp://*:5556");
    EXPECT_EQ(cfg.calibration.intrinsics_path, "config/intrinsics.json");
    EXPECT_EQ(cfg.calibration.extrinsics_path, "config/extrinsics.json");
    EXPECT_EQ(cfg.logging.level, "warn");
    EXPECT_EQ(cfg.logging.output_dir, "/tmp/tracking_core/");
    EXPECT_EQ(cfg.logging.max_file_size_mb, 10);
}

TEST_F(ConfigTest, ThrowsOnMissingRequiredField) {
    // ball.radius_m is absent.
    const std::string yaml = R"(
camera: {device_id: 0, target_fps: 60, width: 640, height: 480, exposure_us: 5000}
laser: {modulation_frequency_hz: 15.0, modulation_duty_cycle: 0.5, psd_power_min: 2500.0, psd_purity_min: 0.5, min_cluster_size_px: 4, max_cluster_size_px: 6000, grace_period_cycles: 2}
safe_for_control: {age_max_ms: 50, laser_settled_speed_m_per_s: 0.05, alignment_tolerance_m: 0.02, min_unsafe_dwell_ms: 200, frame_stale_ms: 100}
ball: {}
zmq: {bind_address: "tcp://*:5556"}
track: {confirm_threshold: 3, predict_timeout_ms: 50, occlude_timeout_ms: 200, retire_timeout_ms: 1000, max_predict_duration_ms: 100}
gating: {max_distance_px: 50}
coordinate: {pixel_uncertainty_stddev_px: 1.0, condition_number_max: 1000, floor_aoi_x_min_m: -1.0, floor_aoi_x_max_m: 5.0, floor_aoi_y_min_m: -1.0, floor_aoi_y_max_m: 5.0}
calibration: {intrinsics_path: "a.json", extrinsics_path: "b.json", aruco_dictionary: "4X4_50", marker_ids: [0, 1], charuco: {squares_x: 5, squares_y: 7, square_length_m: 0.025, marker_length_m: 0.020}}
logging: {level: warn, output_dir: "/tmp/tracking_core/", max_file_size_mb: 10}
pipeline: {ring_buffer_capacity: 4, capture_cpu_core: 2, capture_thread_priority: 80}
frame_quality: {underexposed_threshold: 20, overexposed_threshold: 240, blur_threshold: 100}
)";
    EXPECT_THROW(tracking::Config::load(write_temp(yaml)), tracking::ConfigError);
}

TEST_F(ConfigTest, FrameStaleLimitStaysBetweenAgeMaxAndOneSecond) {
    const auto with_limit = [this](const std::string& value) {
        std::string yaml = kValidYaml;
        const std::string line = "  frame_stale_ms: 100\n";
        yaml.replace(yaml.find(line), line.size(), "  frame_stale_ms: " + value + "\n");
        return write_temp(yaml);
    };
    EXPECT_NO_THROW(tracking::Config::load(with_limit("50")));  // age_max_ms is 50
    EXPECT_THROW(tracking::Config::load(with_limit("49.9")), tracking::ConfigError);
    EXPECT_THROW(tracking::Config::load(with_limit(".nan")), tracking::ConfigError);
    EXPECT_NO_THROW(tracking::Config::load(with_limit("1000")));
    EXPECT_THROW(tracking::Config::load(with_limit("1000.1")), tracking::ConfigError);
    EXPECT_THROW(tracking::Config::load(with_limit(".inf")), tracking::ConfigError);
}

TEST_F(ConfigTest, ThrowsOnMissingRequiredSection) {
    // The entire `laser` section is absent.
    const std::string yaml = R"(
camera: {device_id: 0, target_fps: 60, width: 640, height: 480, exposure_us: 5000}
safe_for_control: {age_max_ms: 50, laser_settled_speed_m_per_s: 0.05, alignment_tolerance_m: 0.02, min_unsafe_dwell_ms: 200, frame_stale_ms: 100}
ball: {radius_m: 0.03, expected_radius_px_min: 10, expected_radius_px_max: 80, min_circularity: 0.7, detection_blur_kernel: 5, brightness_threshold: 200}
zmq: {bind_address: "tcp://*:5556"}
track: {confirm_threshold: 3, predict_timeout_ms: 50, occlude_timeout_ms: 200, retire_timeout_ms: 1000, max_predict_duration_ms: 100}
gating: {max_distance_px: 50}
coordinate: {pixel_uncertainty_stddev_px: 1.0, condition_number_max: 1000, floor_aoi_x_min_m: -1.0, floor_aoi_x_max_m: 5.0, floor_aoi_y_min_m: -1.0, floor_aoi_y_max_m: 5.0}
calibration: {intrinsics_path: "a.json", extrinsics_path: "b.json", aruco_dictionary: "4X4_50", marker_ids: [0, 1], charuco: {squares_x: 5, squares_y: 7, square_length_m: 0.025, marker_length_m: 0.020}}
logging: {level: warn, output_dir: "/tmp/tracking_core/", max_file_size_mb: 10}
pipeline: {ring_buffer_capacity: 4, capture_cpu_core: 2, capture_thread_priority: 80}
frame_quality: {underexposed_threshold: 20, overexposed_threshold: 240, blur_threshold: 100}
)";
    EXPECT_THROW(tracking::Config::load(write_temp(yaml)), tracking::ConfigError);
}

TEST_F(ConfigTest, ThrowsOnTypeMismatch) {
    // ball.radius_m is a non-numeric string.
    const std::string yaml = R"(
camera: {device_id: 0, target_fps: 60, width: 640, height: 480, exposure_us: 5000}
laser: {modulation_frequency_hz: 15.0, modulation_duty_cycle: 0.5, psd_power_min: 2500.0, psd_purity_min: 0.5, min_cluster_size_px: 4, max_cluster_size_px: 6000, grace_period_cycles: 2}
safe_for_control: {age_max_ms: 50, laser_settled_speed_m_per_s: 0.05, alignment_tolerance_m: 0.02, min_unsafe_dwell_ms: 200, frame_stale_ms: 100}
ball: {radius_m: "not_a_number", expected_radius_px_min: 10, expected_radius_px_max: 80, min_circularity: 0.7, detection_blur_kernel: 5, brightness_threshold: 200}
zmq: {bind_address: "tcp://*:5556"}
track: {confirm_threshold: 3, predict_timeout_ms: 50, occlude_timeout_ms: 200, retire_timeout_ms: 1000, max_predict_duration_ms: 100}
gating: {max_distance_px: 50}
coordinate: {pixel_uncertainty_stddev_px: 1.0, condition_number_max: 1000, floor_aoi_x_min_m: -1.0, floor_aoi_x_max_m: 5.0, floor_aoi_y_min_m: -1.0, floor_aoi_y_max_m: 5.0}
calibration: {intrinsics_path: "a.json", extrinsics_path: "b.json", aruco_dictionary: "4X4_50", marker_ids: [0, 1], charuco: {squares_x: 5, squares_y: 7, square_length_m: 0.025, marker_length_m: 0.020}}
logging: {level: warn, output_dir: "/tmp/tracking_core/", max_file_size_mb: 10}
pipeline: {ring_buffer_capacity: 4, capture_cpu_core: 2, capture_thread_priority: 80}
frame_quality: {underexposed_threshold: 20, overexposed_threshold: 240, blur_threshold: 100}
)";
    EXPECT_THROW(tracking::Config::load(write_temp(yaml)), tracking::ConfigError);
}

TEST_F(ConfigTest, ThrowsOnMissingFile) {
    EXPECT_THROW(tracking::Config::load("/nonexistent/path/tracking_core.yaml"),
                 tracking::ConfigError);
}

TEST_F(ConfigTest, ThrowsOnNonMapRoot) {
    // A scalar/sequence root must fail cleanly, not abort the process.
    EXPECT_THROW(tracking::Config::load(write_temp("just a scalar, not a map\n")),
                 tracking::ConfigError);
}

TEST_F(ConfigTest, ThrowsOnNonFiniteThreshold) {
    // A NaN safety threshold must be rejected — it silently disables ADR-007.
    const std::string yaml = R"(
camera: {device_id: 0, target_fps: 60, width: 640, height: 480, exposure_us: 5000}
laser: {modulation_frequency_hz: 15.0, modulation_duty_cycle: 0.5, psd_power_min: 2500.0, psd_purity_min: 0.5, min_cluster_size_px: 4, max_cluster_size_px: 6000, grace_period_cycles: 2}
safe_for_control: {age_max_ms: 50, laser_settled_speed_m_per_s: 0.05, alignment_tolerance_m: .nan, min_unsafe_dwell_ms: 200, frame_stale_ms: 100}
ball: {radius_m: 0.03, expected_radius_px_min: 10, expected_radius_px_max: 80, min_circularity: 0.7, detection_blur_kernel: 5, brightness_threshold: 200}
zmq: {bind_address: "tcp://*:5556"}
track: {confirm_threshold: 3, predict_timeout_ms: 50, occlude_timeout_ms: 200, retire_timeout_ms: 1000, max_predict_duration_ms: 100}
gating: {max_distance_px: 50}
coordinate: {pixel_uncertainty_stddev_px: 1.0, condition_number_max: 1000, floor_aoi_x_min_m: -1.0, floor_aoi_x_max_m: 5.0, floor_aoi_y_min_m: -1.0, floor_aoi_y_max_m: 5.0}
calibration: {intrinsics_path: "a.json", extrinsics_path: "b.json", aruco_dictionary: "4X4_50", marker_ids: [0, 1], charuco: {squares_x: 5, squares_y: 7, square_length_m: 0.025, marker_length_m: 0.020}}
logging: {level: warn, output_dir: "/tmp/tracking_core/", max_file_size_mb: 10}
pipeline: {ring_buffer_capacity: 4, capture_cpu_core: 2, capture_thread_priority: 80}
frame_quality: {underexposed_threshold: 20, overexposed_threshold: 240, blur_threshold: 100}
)";
    EXPECT_THROW(tracking::Config::load(write_temp(yaml)), tracking::ConfigError);
}

TEST_F(ConfigTest, ThrowsOnNonPositiveRadius) {
    const std::string yaml = R"(
camera: {device_id: 0, target_fps: 60, width: 640, height: 480, exposure_us: 5000}
laser: {modulation_frequency_hz: 15.0, modulation_duty_cycle: 0.5, psd_power_min: 2500.0, psd_purity_min: 0.5, min_cluster_size_px: 4, max_cluster_size_px: 6000, grace_period_cycles: 2}
safe_for_control: {age_max_ms: 50, laser_settled_speed_m_per_s: 0.05, alignment_tolerance_m: 0.02, min_unsafe_dwell_ms: 200, frame_stale_ms: 100}
ball: {radius_m: -0.03, expected_radius_px_min: 10, expected_radius_px_max: 80, min_circularity: 0.7, detection_blur_kernel: 5, brightness_threshold: 200}
zmq: {bind_address: "tcp://*:5556"}
track: {confirm_threshold: 3, predict_timeout_ms: 50, occlude_timeout_ms: 200, retire_timeout_ms: 1000, max_predict_duration_ms: 100}
gating: {max_distance_px: 50}
coordinate: {pixel_uncertainty_stddev_px: 1.0, condition_number_max: 1000, floor_aoi_x_min_m: -1.0, floor_aoi_x_max_m: 5.0, floor_aoi_y_min_m: -1.0, floor_aoi_y_max_m: 5.0}
calibration: {intrinsics_path: "a.json", extrinsics_path: "b.json", aruco_dictionary: "4X4_50", marker_ids: [0, 1], charuco: {squares_x: 5, squares_y: 7, square_length_m: 0.025, marker_length_m: 0.020}}
logging: {level: warn, output_dir: "/tmp/tracking_core/", max_file_size_mb: 10}
pipeline: {ring_buffer_capacity: 4, capture_cpu_core: 2, capture_thread_priority: 80}
frame_quality: {underexposed_threshold: 20, overexposed_threshold: 240, blur_threshold: 100}
)";
    EXPECT_THROW(tracking::Config::load(write_temp(yaml)), tracking::ConfigError);
}

// Splices a full valid config around a caller-supplied `camera:` and `laser:`
// line pair, so the TRK-009 detector-config tests can vary just those two
// sections (the window derives from both) without repeating the whole body.
std::string YamlWithCameraLaser(const std::string& camera_line,
                                const std::string& laser_line) {
    return camera_line + "\n" + laser_line + "\n" + R"(
safe_for_control: {age_max_ms: 50, laser_settled_speed_m_per_s: 0.05, alignment_tolerance_m: 0.02, min_unsafe_dwell_ms: 200, frame_stale_ms: 100}
ball: {radius_m: 0.03, expected_radius_px_min: 10, expected_radius_px_max: 80, min_circularity: 0.7, detection_blur_kernel: 5, brightness_threshold: 200}
zmq: {bind_address: "tcp://*:5556"}
track: {confirm_threshold: 3, predict_timeout_ms: 50, occlude_timeout_ms: 200, retire_timeout_ms: 1000, max_predict_duration_ms: 100}
gating: {max_distance_px: 50}
coordinate: {pixel_uncertainty_stddev_px: 1.0, condition_number_max: 1000, floor_aoi_x_min_m: -1.0, floor_aoi_x_max_m: 5.0, floor_aoi_y_min_m: -1.0, floor_aoi_y_max_m: 5.0}
calibration: {intrinsics_path: "a.json", extrinsics_path: "b.json", aruco_dictionary: "4X4_50", marker_ids: [0, 1], charuco: {squares_x: 5, squares_y: 7, square_length_m: 0.025, marker_length_m: 0.020}}
logging: {level: warn, output_dir: "/tmp/tracking_core/", max_file_size_mb: 10}
pipeline: {ring_buffer_capacity: 4, capture_cpu_core: 2, capture_thread_priority: 80}
frame_quality: {underexposed_threshold: 20, overexposed_threshold: 240, blur_threshold: 100}
)";
}

constexpr const char* kCamera60 =
    "camera: {device_id: 0, target_fps: 60, width: 640, height: 480, exposure_us: 5000}";

TEST_F(ConfigTest, ThrowsOnDutyCycleOutOfRange) {
    const std::string yaml = R"(
camera: {device_id: 0, target_fps: 60, width: 640, height: 480, exposure_us: 5000}
laser: {modulation_frequency_hz: 15.0, modulation_duty_cycle: 5.0, psd_power_min: 2500.0, psd_purity_min: 0.5, min_cluster_size_px: 4, max_cluster_size_px: 6000, grace_period_cycles: 2}
safe_for_control: {age_max_ms: 50, laser_settled_speed_m_per_s: 0.05, alignment_tolerance_m: 0.02, min_unsafe_dwell_ms: 200, frame_stale_ms: 100}
ball: {radius_m: 0.03, expected_radius_px_min: 10, expected_radius_px_max: 80, min_circularity: 0.7, detection_blur_kernel: 5, brightness_threshold: 200}
zmq: {bind_address: "tcp://*:5556"}
track: {confirm_threshold: 3, predict_timeout_ms: 50, occlude_timeout_ms: 200, retire_timeout_ms: 1000, max_predict_duration_ms: 100}
gating: {max_distance_px: 50}
coordinate: {pixel_uncertainty_stddev_px: 1.0, condition_number_max: 1000, floor_aoi_x_min_m: -1.0, floor_aoi_x_max_m: 5.0, floor_aoi_y_min_m: -1.0, floor_aoi_y_max_m: 5.0}
calibration: {intrinsics_path: "a.json", extrinsics_path: "b.json", aruco_dictionary: "4X4_50", marker_ids: [0, 1], charuco: {squares_x: 5, squares_y: 7, square_length_m: 0.025, marker_length_m: 0.020}}
logging: {level: warn, output_dir: "/tmp/tracking_core/", max_file_size_mb: 10}
pipeline: {ring_buffer_capacity: 4, capture_cpu_core: 2, capture_thread_priority: 80}
frame_quality: {underexposed_threshold: 20, overexposed_threshold: 240, blur_threshold: 100}
)";
    EXPECT_THROW(tracking::Config::load(write_temp(yaml)), tracking::ConfigError);
}

TEST_F(ConfigTest, ThrowsOnEmptyBindAddress) {
    const std::string yaml = R"(
camera: {device_id: 0, target_fps: 60, width: 640, height: 480, exposure_us: 5000}
laser: {modulation_frequency_hz: 15.0, modulation_duty_cycle: 0.5, psd_power_min: 2500.0, psd_purity_min: 0.5, min_cluster_size_px: 4, max_cluster_size_px: 6000, grace_period_cycles: 2}
safe_for_control: {age_max_ms: 50, laser_settled_speed_m_per_s: 0.05, alignment_tolerance_m: 0.02, min_unsafe_dwell_ms: 200, frame_stale_ms: 100}
ball: {radius_m: 0.03, expected_radius_px_min: 10, expected_radius_px_max: 80, min_circularity: 0.7, detection_blur_kernel: 5, brightness_threshold: 200}
zmq: {bind_address: ""}
track: {confirm_threshold: 3, predict_timeout_ms: 50, occlude_timeout_ms: 200, retire_timeout_ms: 1000, max_predict_duration_ms: 100}
gating: {max_distance_px: 50}
coordinate: {pixel_uncertainty_stddev_px: 1.0, condition_number_max: 1000, floor_aoi_x_min_m: -1.0, floor_aoi_x_max_m: 5.0, floor_aoi_y_min_m: -1.0, floor_aoi_y_max_m: 5.0}
calibration: {intrinsics_path: "a.json", extrinsics_path: "b.json", aruco_dictionary: "4X4_50", marker_ids: [0, 1], charuco: {squares_x: 5, squares_y: 7, square_length_m: 0.025, marker_length_m: 0.020}}
logging: {level: warn, output_dir: "/tmp/tracking_core/", max_file_size_mb: 10}
pipeline: {ring_buffer_capacity: 4, capture_cpu_core: 2, capture_thread_priority: 80}
frame_quality: {underexposed_threshold: 20, overexposed_threshold: 240, blur_threshold: 100}
)";
    EXPECT_THROW(tracking::Config::load(write_temp(yaml)), tracking::ConfigError);
}

TEST_F(ConfigTest, ThrowsOnMissingLoggingSection) {
    const std::string yaml = R"(
camera: {device_id: 0, target_fps: 60, width: 640, height: 480, exposure_us: 5000}
laser: {modulation_frequency_hz: 15.0, modulation_duty_cycle: 0.5, psd_power_min: 2500.0, psd_purity_min: 0.5, min_cluster_size_px: 4, max_cluster_size_px: 6000, grace_period_cycles: 2}
safe_for_control: {age_max_ms: 50, laser_settled_speed_m_per_s: 0.05, alignment_tolerance_m: 0.02, min_unsafe_dwell_ms: 200, frame_stale_ms: 100}
ball: {radius_m: 0.03, expected_radius_px_min: 10, expected_radius_px_max: 80, min_circularity: 0.7, detection_blur_kernel: 5, brightness_threshold: 200}
zmq: {bind_address: "tcp://*:5556"}
track: {confirm_threshold: 3, predict_timeout_ms: 50, occlude_timeout_ms: 200, retire_timeout_ms: 1000, max_predict_duration_ms: 100}
gating: {max_distance_px: 50}
coordinate: {pixel_uncertainty_stddev_px: 1.0, condition_number_max: 1000, floor_aoi_x_min_m: -1.0, floor_aoi_x_max_m: 5.0, floor_aoi_y_min_m: -1.0, floor_aoi_y_max_m: 5.0}
calibration: {intrinsics_path: "a.json", extrinsics_path: "b.json", aruco_dictionary: "4X4_50", marker_ids: [0, 1], charuco: {squares_x: 5, squares_y: 7, square_length_m: 0.025, marker_length_m: 0.020}}
pipeline: {ring_buffer_capacity: 4, capture_cpu_core: 2, capture_thread_priority: 80}
frame_quality: {underexposed_threshold: 20, overexposed_threshold: 240, blur_threshold: 100}
)";
    EXPECT_THROW(tracking::Config::load(write_temp(yaml)), tracking::ConfigError);
}

TEST_F(ConfigTest, ThrowsOnInvalidLogLevel) {
    // "verbose" is not a member of the spdlog level set.
    const std::string yaml = R"(
camera: {device_id: 0, target_fps: 60, width: 640, height: 480, exposure_us: 5000}
laser: {modulation_frequency_hz: 15.0, modulation_duty_cycle: 0.5, psd_power_min: 2500.0, psd_purity_min: 0.5, min_cluster_size_px: 4, max_cluster_size_px: 6000, grace_period_cycles: 2}
safe_for_control: {age_max_ms: 50, laser_settled_speed_m_per_s: 0.05, alignment_tolerance_m: 0.02, min_unsafe_dwell_ms: 200, frame_stale_ms: 100}
ball: {radius_m: 0.03, expected_radius_px_min: 10, expected_radius_px_max: 80, min_circularity: 0.7, detection_blur_kernel: 5, brightness_threshold: 200}
zmq: {bind_address: "tcp://*:5556"}
track: {confirm_threshold: 3, predict_timeout_ms: 50, occlude_timeout_ms: 200, retire_timeout_ms: 1000, max_predict_duration_ms: 100}
gating: {max_distance_px: 50}
coordinate: {pixel_uncertainty_stddev_px: 1.0, condition_number_max: 1000, floor_aoi_x_min_m: -1.0, floor_aoi_x_max_m: 5.0, floor_aoi_y_min_m: -1.0, floor_aoi_y_max_m: 5.0}
calibration: {intrinsics_path: "a.json", extrinsics_path: "b.json", aruco_dictionary: "4X4_50", marker_ids: [0, 1], charuco: {squares_x: 5, squares_y: 7, square_length_m: 0.025, marker_length_m: 0.020}}
logging: {level: verbose, output_dir: "/tmp/tracking_core/", max_file_size_mb: 10}
pipeline: {ring_buffer_capacity: 4, capture_cpu_core: 2, capture_thread_priority: 80}
frame_quality: {underexposed_threshold: 20, overexposed_threshold: 240, blur_threshold: 100}
)";
    try {
        tracking::Config::load(write_temp(yaml));
        FAIL() << "expected ConfigError";
    } catch (const tracking::ConfigError& e) {
        // The error must name the field and list the allowed values.
        EXPECT_NE(std::string(e.what()).find("logging.level"), std::string::npos);
        EXPECT_NE(std::string(e.what()).find("warn"), std::string::npos);
    }
}

TEST_F(ConfigTest, ThrowsOnNonPositiveMaxFileSize) {
    // 300 exceeds the 256 MB upper bound (4 files on RAM-backed tmpfs).
    for (const char* size : {"0", "-5", "300"}) {
        const std::string yaml = std::string(R"(
camera: {device_id: 0, target_fps: 60, width: 640, height: 480, exposure_us: 5000}
laser: {modulation_frequency_hz: 15.0, modulation_duty_cycle: 0.5, psd_power_min: 2500.0, psd_purity_min: 0.5, min_cluster_size_px: 4, max_cluster_size_px: 6000, grace_period_cycles: 2}
safe_for_control: {age_max_ms: 50, laser_settled_speed_m_per_s: 0.05, alignment_tolerance_m: 0.02, min_unsafe_dwell_ms: 200, frame_stale_ms: 100}
ball: {radius_m: 0.03, expected_radius_px_min: 10, expected_radius_px_max: 80, min_circularity: 0.7, detection_blur_kernel: 5, brightness_threshold: 200}
zmq: {bind_address: "tcp://*:5556"}
track: {confirm_threshold: 3, predict_timeout_ms: 50, occlude_timeout_ms: 200, retire_timeout_ms: 1000, max_predict_duration_ms: 100}
gating: {max_distance_px: 50}
coordinate: {pixel_uncertainty_stddev_px: 1.0, condition_number_max: 1000, floor_aoi_x_min_m: -1.0, floor_aoi_x_max_m: 5.0, floor_aoi_y_min_m: -1.0, floor_aoi_y_max_m: 5.0}
calibration: {intrinsics_path: "a.json", extrinsics_path: "b.json", aruco_dictionary: "4X4_50", marker_ids: [0, 1], charuco: {squares_x: 5, squares_y: 7, square_length_m: 0.025, marker_length_m: 0.020}}
pipeline: {ring_buffer_capacity: 4, capture_cpu_core: 2, capture_thread_priority: 80}
frame_quality: {underexposed_threshold: 20, overexposed_threshold: 240, blur_threshold: 100}
logging: {level: warn, output_dir: "/tmp/tracking_core/", max_file_size_mb: )") +
                                 size + "}\n";
        EXPECT_THROW(tracking::Config::load(write_temp(yaml)), tracking::ConfigError)
            << "max_file_size_mb=" << size;
    }
}

TEST_F(ConfigTest, ThrowsOnEmptyLogOutputDir) {
    const std::string yaml = R"(
camera: {device_id: 0, target_fps: 60, width: 640, height: 480, exposure_us: 5000}
laser: {modulation_frequency_hz: 15.0, modulation_duty_cycle: 0.5, psd_power_min: 2500.0, psd_purity_min: 0.5, min_cluster_size_px: 4, max_cluster_size_px: 6000, grace_period_cycles: 2}
safe_for_control: {age_max_ms: 50, laser_settled_speed_m_per_s: 0.05, alignment_tolerance_m: 0.02, min_unsafe_dwell_ms: 200, frame_stale_ms: 100}
ball: {radius_m: 0.03, expected_radius_px_min: 10, expected_radius_px_max: 80, min_circularity: 0.7, detection_blur_kernel: 5, brightness_threshold: 200}
zmq: {bind_address: "tcp://*:5556"}
track: {confirm_threshold: 3, predict_timeout_ms: 50, occlude_timeout_ms: 200, retire_timeout_ms: 1000, max_predict_duration_ms: 100}
gating: {max_distance_px: 50}
coordinate: {pixel_uncertainty_stddev_px: 1.0, condition_number_max: 1000, floor_aoi_x_min_m: -1.0, floor_aoi_x_max_m: 5.0, floor_aoi_y_min_m: -1.0, floor_aoi_y_max_m: 5.0}
calibration: {intrinsics_path: "a.json", extrinsics_path: "b.json", aruco_dictionary: "4X4_50", marker_ids: [0, 1], charuco: {squares_x: 5, squares_y: 7, square_length_m: 0.025, marker_length_m: 0.020}}
logging: {level: warn, output_dir: "", max_file_size_mb: 10}
pipeline: {ring_buffer_capacity: 4, capture_cpu_core: 2, capture_thread_priority: 80}
frame_quality: {underexposed_threshold: 20, overexposed_threshold: 240, blur_threshold: 100}
)";
    EXPECT_THROW(tracking::Config::load(write_temp(yaml)), tracking::ConfigError);
}

TEST_F(ConfigTest, ThrowsOnBadRingBufferCapacity) {
    // Zero, negative, and above the 64-slot pre-allocation ceiling.
    for (const char* cap : {"0", "-2", "100"}) {
        const std::string yaml = std::string(R"(
camera: {device_id: 0, target_fps: 60, width: 640, height: 480, exposure_us: 5000}
laser: {modulation_frequency_hz: 15.0, modulation_duty_cycle: 0.5, psd_power_min: 2500.0, psd_purity_min: 0.5, min_cluster_size_px: 4, max_cluster_size_px: 6000, grace_period_cycles: 2}
safe_for_control: {age_max_ms: 50, laser_settled_speed_m_per_s: 0.05, alignment_tolerance_m: 0.02, min_unsafe_dwell_ms: 200, frame_stale_ms: 100}
ball: {radius_m: 0.03, expected_radius_px_min: 10, expected_radius_px_max: 80, min_circularity: 0.7, detection_blur_kernel: 5, brightness_threshold: 200}
zmq: {bind_address: "tcp://*:5556"}
track: {confirm_threshold: 3, predict_timeout_ms: 50, occlude_timeout_ms: 200, retire_timeout_ms: 1000, max_predict_duration_ms: 100}
gating: {max_distance_px: 50}
coordinate: {pixel_uncertainty_stddev_px: 1.0, condition_number_max: 1000, floor_aoi_x_min_m: -1.0, floor_aoi_x_max_m: 5.0, floor_aoi_y_min_m: -1.0, floor_aoi_y_max_m: 5.0}
calibration: {intrinsics_path: "a.json", extrinsics_path: "b.json", aruco_dictionary: "4X4_50", marker_ids: [0, 1], charuco: {squares_x: 5, squares_y: 7, square_length_m: 0.025, marker_length_m: 0.020}}
logging: {level: warn, output_dir: "/tmp/tracking_core/", max_file_size_mb: 10}
pipeline: {ring_buffer_capacity: )") + cap + ", capture_cpu_core: 2, capture_thread_priority: 80}\nframe_quality: {underexposed_threshold: 20, overexposed_threshold: 240, blur_threshold: 100}\n";
        EXPECT_THROW(tracking::Config::load(write_temp(yaml)), tracking::ConfigError)
            << "ring_buffer_capacity=" << cap;
    }
}

TEST_F(ConfigTest, ThrowsOnBadCalibrationFields) {
    // Each entry is a bad calibration: block; every other section is valid.
    const char* bad_calibs[] = {
        R"(calibration: {intrinsics_path: "a.json", extrinsics_path: "b.json", aruco_dictionary: "BOGUS", marker_ids: [0, 1], charuco: {squares_x: 5, squares_y: 7, square_length_m: 0.025, marker_length_m: 0.020}})",   // unknown dictionary
        R"(calibration: {intrinsics_path: "a.json", extrinsics_path: "b.json", aruco_dictionary: "4X4_50", marker_ids: [], charuco: {squares_x: 5, squares_y: 7, square_length_m: 0.025, marker_length_m: 0.020}})",           // empty marker_ids
        R"(calibration: {intrinsics_path: "a.json", extrinsics_path: "b.json", aruco_dictionary: "4X4_50", marker_ids: [-1], charuco: {squares_x: 5, squares_y: 7, square_length_m: 0.025, marker_length_m: 0.020}})",         // negative id
        R"(calibration: {intrinsics_path: "a.json", extrinsics_path: "b.json", aruco_dictionary: "4X4_50", marker_ids: [0], charuco: {squares_x: 4, squares_y: 7, square_length_m: 0.025, marker_length_m: 0.020}})",          // even squares_x
        R"(calibration: {intrinsics_path: "a.json", extrinsics_path: "b.json", aruco_dictionary: "4X4_50", marker_ids: [0], charuco: {squares_x: 5, squares_y: 7, square_length_m: 0.020, marker_length_m: 0.025}})",          // marker >= square
    };
    for (const char* calib : bad_calibs) {
        const std::string yaml = std::string(R"(
camera: {device_id: 0, target_fps: 60, width: 640, height: 480, exposure_us: 5000}
laser: {modulation_frequency_hz: 15.0, modulation_duty_cycle: 0.5, psd_power_min: 2500.0, psd_purity_min: 0.5, min_cluster_size_px: 4, max_cluster_size_px: 6000, grace_period_cycles: 2}
safe_for_control: {age_max_ms: 50, laser_settled_speed_m_per_s: 0.05, alignment_tolerance_m: 0.02, min_unsafe_dwell_ms: 200, frame_stale_ms: 100}
ball: {radius_m: 0.03, expected_radius_px_min: 10, expected_radius_px_max: 80, min_circularity: 0.7, detection_blur_kernel: 5, brightness_threshold: 200}
zmq: {bind_address: "tcp://*:5556"}
track: {confirm_threshold: 3, predict_timeout_ms: 50, occlude_timeout_ms: 200, retire_timeout_ms: 1000, max_predict_duration_ms: 100}
gating: {max_distance_px: 50}
coordinate: {pixel_uncertainty_stddev_px: 1.0, condition_number_max: 1000, floor_aoi_x_min_m: -1.0, floor_aoi_x_max_m: 5.0, floor_aoi_y_min_m: -1.0, floor_aoi_y_max_m: 5.0}
)") + calib + R"(
logging: {level: warn, output_dir: "/tmp/tracking_core/", max_file_size_mb: 10}
pipeline: {ring_buffer_capacity: 4, capture_cpu_core: 2, capture_thread_priority: 80}
frame_quality: {underexposed_threshold: 20, overexposed_threshold: 240, blur_threshold: 100}
)";
        EXPECT_THROW(tracking::Config::load(write_temp(yaml)), tracking::ConfigError) << calib;
    }
}

TEST_F(ConfigTest, ThrowsOnBadBallDetectorFields) {
    // Each entry is a bad ball: block; every other section is valid.
    const char* bad_balls[] = {
        "ball: {radius_m: 0.03, expected_radius_px_min: 80, expected_radius_px_max: 10, min_circularity: 0.7, detection_blur_kernel: 5, brightness_threshold: 200}",   // min >= max
        "ball: {radius_m: 0.03, expected_radius_px_min: 10, expected_radius_px_max: 80, min_circularity: 0.0, detection_blur_kernel: 5, brightness_threshold: 200}",     // circularity 0
        "ball: {radius_m: 0.03, expected_radius_px_min: 10, expected_radius_px_max: 80, min_circularity: 1.5, detection_blur_kernel: 5, brightness_threshold: 200}",     // circularity > 1
        "ball: {radius_m: 0.03, expected_radius_px_min: 10, expected_radius_px_max: 80, min_circularity: 0.7, detection_blur_kernel: 4, brightness_threshold: 200}",     // even kernel
        "ball: {radius_m: 0.03, expected_radius_px_min: 10, expected_radius_px_max: 80, min_circularity: 0.7, detection_blur_kernel: 5, brightness_threshold: 0}",       // brightness out of range
    };
    for (const char* ball : bad_balls) {
        const std::string yaml = std::string(R"(
camera: {device_id: 0, target_fps: 60, width: 640, height: 480, exposure_us: 5000}
laser: {modulation_frequency_hz: 15.0, modulation_duty_cycle: 0.5, psd_power_min: 2500.0, psd_purity_min: 0.5, min_cluster_size_px: 4, max_cluster_size_px: 6000, grace_period_cycles: 2}
safe_for_control: {age_max_ms: 50, laser_settled_speed_m_per_s: 0.05, alignment_tolerance_m: 0.02, min_unsafe_dwell_ms: 200, frame_stale_ms: 100}
)") + ball + R"(
zmq: {bind_address: "tcp://*:5556"}
track: {confirm_threshold: 3, predict_timeout_ms: 50, occlude_timeout_ms: 200, retire_timeout_ms: 1000, max_predict_duration_ms: 100}
gating: {max_distance_px: 50}
coordinate: {pixel_uncertainty_stddev_px: 1.0, condition_number_max: 1000, floor_aoi_x_min_m: -1.0, floor_aoi_x_max_m: 5.0, floor_aoi_y_min_m: -1.0, floor_aoi_y_max_m: 5.0}
calibration: {intrinsics_path: "a.json", extrinsics_path: "b.json", aruco_dictionary: "4X4_50", marker_ids: [0, 1], charuco: {squares_x: 5, squares_y: 7, square_length_m: 0.025, marker_length_m: 0.020}}
logging: {level: warn, output_dir: "/tmp/tracking_core/", max_file_size_mb: 10}
pipeline: {ring_buffer_capacity: 4, capture_cpu_core: 2, capture_thread_priority: 80}
frame_quality: {underexposed_threshold: 20, overexposed_threshold: 240, blur_threshold: 100}
)";
        EXPECT_THROW(tracking::Config::load(write_temp(yaml)), tracking::ConfigError) << ball;
    }
}

TEST_F(ConfigTest, ThrowsOnInvertedExposureThresholds) {
    const std::string yaml = R"(
camera: {device_id: 0, target_fps: 60, width: 640, height: 480, exposure_us: 5000}
laser: {modulation_frequency_hz: 15.0, modulation_duty_cycle: 0.5, psd_power_min: 2500.0, psd_purity_min: 0.5, min_cluster_size_px: 4, max_cluster_size_px: 6000, grace_period_cycles: 2}
safe_for_control: {age_max_ms: 50, laser_settled_speed_m_per_s: 0.05, alignment_tolerance_m: 0.02, min_unsafe_dwell_ms: 200, frame_stale_ms: 100}
ball: {radius_m: 0.03, expected_radius_px_min: 10, expected_radius_px_max: 80, min_circularity: 0.7, detection_blur_kernel: 5, brightness_threshold: 200}
zmq: {bind_address: "tcp://*:5556"}
track: {confirm_threshold: 3, predict_timeout_ms: 50, occlude_timeout_ms: 200, retire_timeout_ms: 1000, max_predict_duration_ms: 100}
gating: {max_distance_px: 50}
coordinate: {pixel_uncertainty_stddev_px: 1.0, condition_number_max: 1000, floor_aoi_x_min_m: -1.0, floor_aoi_x_max_m: 5.0, floor_aoi_y_min_m: -1.0, floor_aoi_y_max_m: 5.0}
calibration: {intrinsics_path: "a.json", extrinsics_path: "b.json", aruco_dictionary: "4X4_50", marker_ids: [0, 1], charuco: {squares_x: 5, squares_y: 7, square_length_m: 0.025, marker_length_m: 0.020}}
logging: {level: warn, output_dir: "/tmp/tracking_core/", max_file_size_mb: 10}
pipeline: {ring_buffer_capacity: 4, capture_cpu_core: 2, capture_thread_priority: 80}
frame_quality: {underexposed_threshold: 240, overexposed_threshold: 20, blur_threshold: 100}
)";
    EXPECT_THROW(tracking::Config::load(write_temp(yaml)), tracking::ConfigError);
}

TEST_F(ConfigTest, ThrowsOnCaptureThreadPriorityOutOfRange) {
    // SCHED_FIFO priorities are 1-99.
    for (const char* prio : {"0", "100"}) {
        const std::string yaml = std::string(R"(
camera: {device_id: 0, target_fps: 60, width: 640, height: 480, exposure_us: 5000}
laser: {modulation_frequency_hz: 15.0, modulation_duty_cycle: 0.5, psd_power_min: 2500.0, psd_purity_min: 0.5, min_cluster_size_px: 4, max_cluster_size_px: 6000, grace_period_cycles: 2}
safe_for_control: {age_max_ms: 50, laser_settled_speed_m_per_s: 0.05, alignment_tolerance_m: 0.02, min_unsafe_dwell_ms: 200, frame_stale_ms: 100}
ball: {radius_m: 0.03, expected_radius_px_min: 10, expected_radius_px_max: 80, min_circularity: 0.7, detection_blur_kernel: 5, brightness_threshold: 200}
zmq: {bind_address: "tcp://*:5556"}
track: {confirm_threshold: 3, predict_timeout_ms: 50, occlude_timeout_ms: 200, retire_timeout_ms: 1000, max_predict_duration_ms: 100}
gating: {max_distance_px: 50}
coordinate: {pixel_uncertainty_stddev_px: 1.0, condition_number_max: 1000, floor_aoi_x_min_m: -1.0, floor_aoi_x_max_m: 5.0, floor_aoi_y_min_m: -1.0, floor_aoi_y_max_m: 5.0}
calibration: {intrinsics_path: "a.json", extrinsics_path: "b.json", aruco_dictionary: "4X4_50", marker_ids: [0, 1], charuco: {squares_x: 5, squares_y: 7, square_length_m: 0.025, marker_length_m: 0.020}}
logging: {level: warn, output_dir: "/tmp/tracking_core/", max_file_size_mb: 10}
pipeline: {ring_buffer_capacity: 4, capture_cpu_core: 2, capture_thread_priority: )") + prio + "}\nframe_quality: {underexposed_threshold: 20, overexposed_threshold: 240, blur_threshold: 100}\n";
        EXPECT_THROW(tracking::Config::load(write_temp(yaml)), tracking::ConfigError)
            << "capture_thread_priority=" << prio;
    }
}

TEST_F(ConfigTest, ThrowsOnNonPositiveFrameDimensions) {
    const std::string yaml = R"(
camera: {device_id: 0, target_fps: 60, width: 0, height: 480, exposure_us: 5000}
laser: {modulation_frequency_hz: 15.0, modulation_duty_cycle: 0.5, psd_power_min: 2500.0, psd_purity_min: 0.5, min_cluster_size_px: 4, max_cluster_size_px: 6000, grace_period_cycles: 2}
safe_for_control: {age_max_ms: 50, laser_settled_speed_m_per_s: 0.05, alignment_tolerance_m: 0.02, min_unsafe_dwell_ms: 200, frame_stale_ms: 100}
ball: {radius_m: 0.03, expected_radius_px_min: 10, expected_radius_px_max: 80, min_circularity: 0.7, detection_blur_kernel: 5, brightness_threshold: 200}
zmq: {bind_address: "tcp://*:5556"}
track: {confirm_threshold: 3, predict_timeout_ms: 50, occlude_timeout_ms: 200, retire_timeout_ms: 1000, max_predict_duration_ms: 100}
gating: {max_distance_px: 50}
coordinate: {pixel_uncertainty_stddev_px: 1.0, condition_number_max: 1000, floor_aoi_x_min_m: -1.0, floor_aoi_x_max_m: 5.0, floor_aoi_y_min_m: -1.0, floor_aoi_y_max_m: 5.0}
calibration: {intrinsics_path: "a.json", extrinsics_path: "b.json", aruco_dictionary: "4X4_50", marker_ids: [0, 1], charuco: {squares_x: 5, squares_y: 7, square_length_m: 0.025, marker_length_m: 0.020}}
logging: {level: warn, output_dir: "/tmp/tracking_core/", max_file_size_mb: 10}
pipeline: {ring_buffer_capacity: 4, capture_cpu_core: 2, capture_thread_priority: 80}
frame_quality: {underexposed_threshold: 20, overexposed_threshold: 240, blur_threshold: 100}
)";
    EXPECT_THROW(tracking::Config::load(write_temp(yaml)), tracking::ConfigError);
}

TEST_F(ConfigTest, ThrowsOnBadTrackFields) {
    // Each entry is a bad track: block; every other section is valid.
    const char* bad_tracks[] = {
        "track: {confirm_threshold: 0, predict_timeout_ms: 50, occlude_timeout_ms: 200, retire_timeout_ms: 1000, max_predict_duration_ms: 100}",     // threshold < 1
        "track: {confirm_threshold: 3, predict_timeout_ms: 0, occlude_timeout_ms: 200, retire_timeout_ms: 1000, max_predict_duration_ms: 100}",      // predict <= 0
        "track: {confirm_threshold: 3, predict_timeout_ms: 200, occlude_timeout_ms: 200, retire_timeout_ms: 1000, max_predict_duration_ms: 100}",    // occlude <= predict
        "track: {confirm_threshold: 3, predict_timeout_ms: 50, occlude_timeout_ms: 1000, retire_timeout_ms: 1000, max_predict_duration_ms: 100}",    // retire <= occlude
        "track: {confirm_threshold: 3, predict_timeout_ms: 50, occlude_timeout_ms: 200, retire_timeout_ms: 1000, max_predict_duration_ms: .nan}",    // NaN silently disables the cap
    };
    for (const char* track : bad_tracks) {
        const std::string yaml = std::string(R"(
camera: {device_id: 0, target_fps: 60, width: 640, height: 480, exposure_us: 5000}
laser: {modulation_frequency_hz: 15.0, modulation_duty_cycle: 0.5, psd_power_min: 2500.0, psd_purity_min: 0.5, min_cluster_size_px: 4, max_cluster_size_px: 6000, grace_period_cycles: 2}
safe_for_control: {age_max_ms: 50, laser_settled_speed_m_per_s: 0.05, alignment_tolerance_m: 0.02, min_unsafe_dwell_ms: 200, frame_stale_ms: 100}
ball: {radius_m: 0.03, expected_radius_px_min: 10, expected_radius_px_max: 80, min_circularity: 0.7, detection_blur_kernel: 5, brightness_threshold: 200}
zmq: {bind_address: "tcp://*:5556"}
)") + track + R"(
calibration: {intrinsics_path: "a.json", extrinsics_path: "b.json", aruco_dictionary: "4X4_50", marker_ids: [0, 1], charuco: {squares_x: 5, squares_y: 7, square_length_m: 0.025, marker_length_m: 0.020}}
logging: {level: warn, output_dir: "/tmp/tracking_core/", max_file_size_mb: 10}
pipeline: {ring_buffer_capacity: 4, capture_cpu_core: 2, capture_thread_priority: 80}
frame_quality: {underexposed_threshold: 20, overexposed_threshold: 240, blur_threshold: 100}
)";
        EXPECT_THROW(tracking::Config::load(write_temp(yaml)), tracking::ConfigError) << track;
    }
}

TEST_F(ConfigTest, ThrowsOnBadGatingFields) {
    // Each entry is a bad gating: block; every other section is valid.
    const char* bad_gatings[] = {
        "gating: {max_distance_px: 0}",     // zero gate associates nothing
        "gating: {max_distance_px: -10}",   // negative
        "gating: {max_distance_px: .nan}",  // NaN silently disables gating
    };
    for (const char* gating : bad_gatings) {
        const std::string yaml = std::string(R"(
camera: {device_id: 0, target_fps: 60, width: 640, height: 480, exposure_us: 5000}
laser: {modulation_frequency_hz: 15.0, modulation_duty_cycle: 0.5, psd_power_min: 2500.0, psd_purity_min: 0.5, min_cluster_size_px: 4, max_cluster_size_px: 6000, grace_period_cycles: 2}
safe_for_control: {age_max_ms: 50, laser_settled_speed_m_per_s: 0.05, alignment_tolerance_m: 0.02, min_unsafe_dwell_ms: 200, frame_stale_ms: 100}
ball: {radius_m: 0.03, expected_radius_px_min: 10, expected_radius_px_max: 80, min_circularity: 0.7, detection_blur_kernel: 5, brightness_threshold: 200}
zmq: {bind_address: "tcp://*:5556"}
track: {confirm_threshold: 3, predict_timeout_ms: 50, occlude_timeout_ms: 200, retire_timeout_ms: 1000, max_predict_duration_ms: 100}
)") + gating + R"(
calibration: {intrinsics_path: "a.json", extrinsics_path: "b.json", aruco_dictionary: "4X4_50", marker_ids: [0, 1], charuco: {squares_x: 5, squares_y: 7, square_length_m: 0.025, marker_length_m: 0.020}}
logging: {level: warn, output_dir: "/tmp/tracking_core/", max_file_size_mb: 10}
pipeline: {ring_buffer_capacity: 4, capture_cpu_core: 2, capture_thread_priority: 80}
frame_quality: {underexposed_threshold: 20, overexposed_threshold: 240, blur_threshold: 100}
)";
        EXPECT_THROW(tracking::Config::load(write_temp(yaml)), tracking::ConfigError) << gating;
    }
}

// ─── TRK-009 modulation-detector config (KTD-8) ──────────────────────────────

TEST_F(ConfigTest, AcceptsValidLaserDetectorFields) {
    const std::string laser =
        "laser: {modulation_frequency_hz: 15.0, modulation_duty_cycle: 0.5, "
        "psd_power_min: 2500.0, psd_purity_min: 0.5, min_cluster_size_px: 4, "
        "max_cluster_size_px: 6000, grace_period_cycles: 2}";
    EXPECT_NO_THROW(tracking::Config::load(write_temp(YamlWithCameraLaser(kCamera60, laser))));
}

TEST_F(ConfigTest, ThrowsWhenLaserDetectorFieldMissing) {
    // psd_power_min omitted — the walk must fail on the absent required field.
    const std::string laser =
        "laser: {modulation_frequency_hz: 15.0, modulation_duty_cycle: 0.5, "
        "psd_purity_min: 0.5, min_cluster_size_px: 4, max_cluster_size_px: 6000, "
        "grace_period_cycles: 2}";
    EXPECT_THROW(tracking::Config::load(write_temp(YamlWithCameraLaser(kCamera60, laser))),
                 tracking::ConfigError);
}

TEST_F(ConfigTest, RejectsPurityFloorAtOrBelowStepPurity) {
    // KTD-2 structural floor: <= 0.4 would reopen luminance-step admission
    // (worst-case step scores 1/3). 0.40 exactly must be rejected; 0.41 accepted.
    const char* fmt = "laser: {modulation_frequency_hz: 15.0, modulation_duty_cycle: 0.5, "
                      "psd_power_min: 2500.0, psd_purity_min: %s, min_cluster_size_px: 4, "
                      "max_cluster_size_px: 6000, grace_period_cycles: 2}";
    char buf[256];
    std::snprintf(buf, sizeof(buf), fmt, "0.40");
    EXPECT_THROW(tracking::Config::load(write_temp(YamlWithCameraLaser(kCamera60, buf))),
                 tracking::ConfigError);
    std::snprintf(buf, sizeof(buf), fmt, "0.41");
    EXPECT_NO_THROW(tracking::Config::load(write_temp(YamlWithCameraLaser(kCamera60, buf))));
}

TEST_F(ConfigTest, RejectsPurityFloorNothingCanExceed) {
    // A pure tone scores exactly 1.0 and the gate is strict, so 1.0 would load a
    // detector that can never fire.
    const auto laser_with_purity = [](const char* purity) {
        return std::string("laser: {modulation_frequency_hz: 15.0, modulation_duty_cycle: 0.5, "
                           "psd_power_min: 2500.0, psd_purity_min: ") +
               purity +
               ", min_cluster_size_px: 4, max_cluster_size_px: 6000, grace_period_cycles: 2}";
    };
    EXPECT_THROW(tracking::Config::load(
                     write_temp(YamlWithCameraLaser(kCamera60, laser_with_purity("1.0")))),
                 tracking::ConfigError);
    EXPECT_NO_THROW(tracking::Config::load(
        write_temp(YamlWithCameraLaser(kCamera60, laser_with_purity("0.99")))));
}

TEST_F(ConfigTest, RejectsGracePeriodBelowTwoCycles) {
    const std::string laser =
        "laser: {modulation_frequency_hz: 15.0, modulation_duty_cycle: 0.5, "
        "psd_power_min: 2500.0, psd_purity_min: 0.5, min_cluster_size_px: 4, "
        "max_cluster_size_px: 6000, grace_period_cycles: 1}";
    EXPECT_THROW(tracking::Config::load(write_temp(YamlWithCameraLaser(kCamera60, laser))),
                 tracking::ConfigError);
}

TEST_F(ConfigTest, RejectsNonPositiveClusterAreaOrdering) {
    const std::string laser =
        "laser: {modulation_frequency_hz: 15.0, modulation_duty_cycle: 0.5, "
        "psd_power_min: 2500.0, psd_purity_min: 0.5, min_cluster_size_px: 6000, "
        "max_cluster_size_px: 6000, grace_period_cycles: 2}";  // max not > min
    EXPECT_THROW(tracking::Config::load(write_temp(YamlWithCameraLaser(kCamera60, laser))),
                 tracking::ConfigError);
}

TEST_F(ConfigTest, RejectsNonIntegralCorrelationWindow) {
    // 2 * 60 / 16 = 7.5 — not an integer number of frames per two periods.
    const std::string laser =
        "laser: {modulation_frequency_hz: 16.0, modulation_duty_cycle: 0.5, "
        "psd_power_min: 2500.0, psd_purity_min: 0.5, min_cluster_size_px: 4, "
        "max_cluster_size_px: 6000, grace_period_cycles: 2}";
    EXPECT_THROW(tracking::Config::load(write_temp(YamlWithCameraLaser(kCamera60, laser))),
                 tracking::ConfigError);
}

TEST_F(ConfigTest, RejectsCorrelationWindowBelowEight) {
    // 30 fps / 15 Hz -> window 4 (< 8): the KTD-1 step-equivalence floor.
    const char* camera30 =
        "camera: {device_id: 0, target_fps: 30, width: 640, height: 480, exposure_us: 5000}";
    const std::string laser =
        "laser: {modulation_frequency_hz: 15.0, modulation_duty_cycle: 0.5, "
        "psd_power_min: 2500.0, psd_purity_min: 0.5, min_cluster_size_px: 4, "
        "max_cluster_size_px: 6000, grace_period_cycles: 2}";
    EXPECT_THROW(tracking::Config::load(write_temp(YamlWithCameraLaser(camera30, laser))),
                 tracking::ConfigError);
}

#ifdef TRACKING_CORE_CONFIG_TEMPLATE
TEST(ConfigTemplateTest, ShippedTemplateLoads) {
    // The shipped config/tracking_core.yaml must load through the real loader —
    // catches struct-vs-template drift (a field in one but not the other).
    EXPECT_NO_THROW(tracking::Config::load(TRACKING_CORE_CONFIG_TEMPLATE));
}
#endif

}  // namespace
