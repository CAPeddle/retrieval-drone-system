// TRK-009d / U8: cost of the shipped laser detector against the frozen reference.
//
// Times push_frame() + detect() per frame (the R10 definition). Limits on the median on
// the Pi 5: 4 ms for normal scenes, 6 ms pinned for whole-frame flicker ("flood" below).
// Then it times the per-frame loop (quality gate + ball detector) without a laser
// detector, with the reference and with the shipped one. The arms alternate inside
// every repeat, so a change in machine load hits all of them alike.
//
// Run it alone on an idle machine, in Release, pinned (OpenCV then uses one thread) and
// again unpinned:
//   [taskset -c 3] ./modulation_detector_bench <path/to/tracking_core.yaml>
// Only Pi 5 numbers count as evidence for the budget. Never registered with ctest.

#include "ball_detector.hpp"
#include "config.hpp"
#include "frame_quality.hpp"
#include "modulation_detector.hpp"
#include "modulation_detector_reference.hpp"
#include "modulation_fixture.hpp"

#include <opencv2/core.hpp>
#include <opencv2/imgproc.hpp>

#include <algorithm>
#include <array>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <functional>
#include <string>
#include <vector>

namespace {

namespace mod = modulation_fixture;

constexpr int kRepeats = 10;
constexpr int kFramesPerRepeat = 60;
constexpr int kPool = 16;  // four modulation periods, so looping keeps the phase

// Keeps the optimiser from discarding a timed result.
volatile std::uint64_t g_sink = 0;

struct Scene {
    std::string name;
    std::vector<cv::Mat> frames;  // BGR, as the capture path delivers them
};

Scene make_scene(const std::string& name, const std::vector<mod::Frame>& source) {
    Scene scene{name, {}};
    for (const mod::Frame& f : source) {
        cv::Mat bgr;
        cv::cvtColor(f.image, bgr, cv::COLOR_GRAY2BGR);
        scene.frames.push_back(bgr);
    }
    return scene;
}

std::vector<Scene> make_scenes() {
    mod::DotSpec dot;
    dot.amplitude = 80.0;
    mod::DotSpec none;
    none.amplitude = 0.0;
    // The clustering's bounding box saves nothing here: room light flickering on the modulation bin, so
    // admitted pixels form ragged clusters all over the frame. Of the flicker strengths
    // tried (6 to 18 levels at this noise), 12 was the slowest.
    std::vector<mod::Frame> flood = mod::modulated_dot(4, none, kPool, 100.0, 9.0);
    for (int i = 0; i < kPool; ++i) {
        if (mod::square_on(none.freq_hz, 0.0, i)) {
            flood[static_cast<std::size_t>(i)].image += cv::Scalar(12);
        }
    }
    return {make_scene("laser", mod::modulated_dot(1, dot, kPool, 100.0, 3.0)),
            make_scene("noise", mod::modulated_dot(2, none, kPool, 100.0, 3.0)),
            make_scene("step", mod::static_step(3, kPool / 2, kPool)),
            make_scene("flood", flood)};
}

double percentile(std::vector<double> v, double q) {
    std::sort(v.begin(), v.end());
    return v[static_cast<std::size_t>(q * static_cast<double>(v.size() - 1))];
}

// One configuration under test: per-frame milliseconds, grouped by repeat.
struct Arm {
    std::string name;
    std::function<void(const cv::Mat&, const tracking::FrameMetadata&)> step;
    std::vector<double> samples;
    std::vector<double> repeat_medians;
};

void run(const Scene& scene, std::vector<Arm>& arms) {
    std::uint64_t sequence = 0;
    for (int r = 0; r < kRepeats; ++r) {
        for (Arm& arm : arms) {
            std::vector<double> repeat;
            // The first kPool frames refill the window after the other arms ran.
            for (int i = 0; i < kPool + kFramesPerRepeat; ++i) {
                const std::uint64_t seq = sequence + static_cast<std::uint64_t>(i);
                const tracking::FrameMetadata meta = mod::detail::make_meta(
                    seq, static_cast<std::int64_t>(seq) * mod::kFramePeriodNs);
                const auto start = std::chrono::steady_clock::now();
                arm.step(scene.frames[static_cast<std::size_t>(i % kPool)], meta);
                const std::chrono::duration<double, std::milli> elapsed =
                    std::chrono::steady_clock::now() - start;
                if (i >= kPool) {
                    repeat.push_back(elapsed.count());
                }
            }
            arm.repeat_medians.push_back(percentile(repeat, 0.5));
            arm.samples.insert(arm.samples.end(), repeat.begin(), repeat.end());
        }
        sequence += 1000;  // a gap, so every arm starts its next repeat with a flush
    }
    for (const Arm& arm : arms) {
        std::printf("%-6s %-22s %7.3f %7.3f %7.3f %8.3f\n", scene.name.c_str(),
                    arm.name.c_str(), percentile(arm.repeat_medians, 0.0),
                    percentile(arm.repeat_medians, 0.5), percentile(arm.repeat_medians, 1.0),
                    percentile(arm.samples, 0.99));
    }
}

void run_all(const tracking::Config& config, const std::vector<Scene>& scenes) {
    modulation_reference::ReferenceModulationDetector reference(
        config.laser, config.camera.target_fps, mod::kRows, mod::kCols);
    tracking::ModulationDetector shipped(config.laser, config.camera.target_fps, mod::kRows,
                                         mod::kCols);
    tracking::FrameQualityAssessor quality(config.frame_quality, mod::kRows, mod::kCols);
    tracking::BallDetector ball(config.ball, mod::kRows, mod::kCols);

    const auto detector_step = [](auto& detector) {
        return [&detector](const cv::Mat& frame, const tracking::FrameMetadata& meta) {
            detector.push_frame(frame, meta);
            g_sink = g_sink + (detector.detect().has_value() ? 1U : 0U);
        };
    };
    const auto loop = [&](const cv::Mat& frame) {
        g_sink = g_sink + static_cast<std::uint64_t>(quality.assess(frame));
        g_sink = g_sink + (ball.detect(frame).has_value() ? 1U : 0U);
    };

    std::printf("%-6s %-22s %7s %7s %7s %8s   ms/frame; min/med/max over %d repeat medians\n",
                "scene", "arm", "min", "median", "max", "p99", kRepeats);
    for (const Scene& scene : scenes) {
        std::vector<Arm> arms = {{"detector: reference", detector_step(reference), {}, {}},
                                 {"detector: shipped", detector_step(shipped), {}, {}}};
        run(scene, arms);
    }
    std::vector<Arm> arms = {
        {"loop: no laser", [&](const auto& f, const auto&) { loop(f); }, {}, {}},
        {"loop: + reference",
         [&](const auto& f, const auto& m) { loop(f); detector_step(reference)(f, m); }, {}, {}},
        {"loop: + shipped",
         [&](const auto& f, const auto& m) { loop(f); detector_step(shipped)(f, m); }, {}, {}}};
    run(scenes.front(), arms);
}

void print_load(const char* when) {
    std::array<double, 3> load{};
    if (getloadavg(load.data(), 3) == 3) {
        std::printf("load average %s: %.2f %.2f %.2f\n", when, load[0], load[1], load[2]);
    }
}

}  // namespace

int main(int argc, char** argv) {
    if (argc != 2) {
        std::fprintf(stderr, "usage: %s <tracking_core.yaml>\n", argv[0]);
        return 2;
    }
#ifndef NDEBUG
    std::printf("DEBUG build: these timings are not evidence\n");
#endif
    const tracking::Config config = tracking::Config::load(argv[1]);
    const std::vector<Scene> scenes = make_scenes();
    print_load("before");
    std::printf("OpenCV threads: %d\n", cv::getNumThreads());
    run_all(config, scenes);
    print_load("after");
    return 0;
}
