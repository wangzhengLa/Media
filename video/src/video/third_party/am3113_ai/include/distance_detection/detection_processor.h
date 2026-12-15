#ifndef DETECTION_PROCESSOR_H
#define DETECTION_PROCESSOR_H

#include <memory>
#include <string>
#include <tuple>
#include <utility>
#include <vector>
#include "camera_intrinsics.h"
#include "data_type.h"
#include "pixel_converter.h"
#include "simple_json.h"

#ifdef HAVE_YAML_CPP
#include <yaml-cpp/yaml.h>
#endif

/**
 * @brief 检测结果处理器
 *
 * 保持与原 am3113_pixel_to_physical 完全一致的对外接口，
 * 内部测距由查表替换为基于相机内参 + 地面外参的几何投影测距。
 */
class DetectionProcessor {
private:
    SimpleJson size_ranges_config_;
#ifdef HAVE_YAML_CPP
    YAML::Node yaml_size_ranges_config_;
#endif
    std::unique_ptr<PixelConverter> pixel_converter_;
    std::shared_ptr<CameraIntrinsics> camera_intrinsics_;
    std::shared_ptr<AppConfig> app_config_;

    bool isSizeReasonableForLabel(const std::string& label, double size_y) const;

public:
    DetectionProcessor() = default;

    // 保留与原 am3113_pixel_to_physical 完全一致的对外接口
    void initializeDistanceTable(const std::string& table_path, std::shared_ptr<AppConfig> config);
    void setSizeRangesConfigFromJson(const std::string& json_file);
    void setSizeRangesConfig(const SimpleJson& config);
    bool initializeCameraIntrinsics(const std::string& intrinsics_file);

#ifdef HAVE_YAML_CPP
    void setSizeRangesConfig(const YAML::Node& config);
#endif

    std::tuple<bool, double, double, double, std::string> isDetectionReasonable(
        DetectionResult& det, DetectionType type);

    bool convertPixelToCameraCoordinates(DetectionResult& det);

    DetectionResult processBoxDetectionResult(DetectionResult& det, DetectionType type);
    DetectionResult processPointDetection(DetectionResult& det);
    std::vector<DetectionResult> processDetectionInput(const DetectionInput& input);
    std::vector<DetectionResult> processWireDetection(const DetectionInput& input);
};

#endif  // DETECTION_PROCESSOR_H
