#ifndef PIXEL_CONVERTER_H
#define PIXEL_CONVERTER_H

#include <memory>
#include <string>
#include <utility>
#include "app_config.h"
#include "camera_intrinsics.h"
#include "ground_distance_estimator.h"

/**
 * @brief 像素坐标到物理坐标转换器（保持原 PixelConverter 对外接口，内部改为几何投影测距）
 *
 * 与原接口完全一致：
 * - queryPhysicalLocation(pixel_x, pixel_y) 返回 (forward_z, lateral_x)，单位 cm
 * - 不再依赖二进制 distance_table 文件，直接使用相机内参与地面几何外参实时计算
 */
class PixelConverter {
public:
    explicit PixelConverter(const std::string& table_path, std::shared_ptr<AppConfig> config = nullptr);

    std::pair<double, double> queryPhysicalLocation(int pixel_x, int pixel_y);
    GroundPointResult queryGroundPoint(double pixel_x, double pixel_y) const;

    bool isValidPixelCoordinate(int pixel_x, int pixel_y) const;

    std::pair<int, int> getImgxRange() const;
    std::pair<int, int> getImgyRange() const;
    int getXMin() const;
    int getXMax() const;
    int getYMin() const;
    int getYMax() const;

    bool setCameraIntrinsics(std::shared_ptr<CameraIntrinsics> intrinsics);
    std::shared_ptr<GroundDistanceEstimator> getGroundEstimator() const { return estimator_; }

private:
    std::string table_path_;
    std::shared_ptr<AppConfig> config_;
    std::shared_ptr<CameraIntrinsics> intrinsics_;
    std::shared_ptr<GroundDistanceEstimator> estimator_;

    std::pair<int, int> IMGX_RANGE;
    std::pair<int, int> IMGY_RANGE;
    int X_MIN, X_MAX, Y_MIN, Y_MAX;
};

#endif  // PIXEL_CONVERTER_H
