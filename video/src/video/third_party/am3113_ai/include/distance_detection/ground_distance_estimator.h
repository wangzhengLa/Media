#ifndef GROUND_DISTANCE_ESTIMATOR_H
#define GROUND_DISTANCE_ESTIMATOR_H

#include <array>
#include <memory>
#include <string>
#include <utility>
#include "app_config.h"
#include "camera_intrinsics.h"

struct GroundPointResult {
    bool valid = false;
    double forward_z = 0.0;        // 前方垂直距离 Z = Z_cam + z_offset (cm)
    double lateral_x = 0.0;        // 左右横向偏移 X (cm, 右正左负)
    double ground_distance = 0.0;  // 地面直线斜距 sqrt(X^2 + Z^2) (cm)
    double camera_z = 0.0;         // 相对相机光心的前方距离 Z_cam (cm)
    double primary_distance = 0.0; // 按 distance_mode 选定的主距离 (cm)
};

/**
 * @brief 基于单目地面平面投影的物理距离估计器
 *
 * 无需 distance_table 或 mapx/mapy，直接通过相机内参 (K, dist) 与地面外参
 * (H, pitch, roll, yaw, z_offset) 将地面接触点像素 (u, v) 反投影到地面平面 Y_w = H，
 * 求解前方垂直距离 Z、横向偏移 X 与地面直线距离 D。
 *
 * 旋转矩阵定义与 Python 版 GroundDistanceEstimator 完全一致：
 *   R_c2w = R_yaw(yaw) * R_pitch(pitch) * R_roll(roll)
 *   - pitch > 0: 相机低头
 *   - roll  > 0: 相机顺时针右倾
 *   - yaw   > 0: 镜头向右偏
 */
class GroundDistanceEstimator {
public:
    GroundDistanceEstimator();
    GroundDistanceEstimator(std::shared_ptr<CameraIntrinsics> intrinsics,
                            std::shared_ptr<AppConfig> config);

    bool initialize(std::shared_ptr<CameraIntrinsics> intrinsics,
                    std::shared_ptr<AppConfig> config);

    bool isInitialized() const { return is_initialized_; }

    bool isValidPixelCoordinate(double pixel_x, double pixel_y) const;

    GroundPointResult pixelToGround(double u, double v,
                                    int img_w = 0, int img_h = 0) const;

    // 使用自定义已去畸变相机矩阵（如 OpenCV getOptimalNewCameraMatrix 输出的 new_K）
    GroundPointResult pixelToGroundWithNewK(double u, double v,
                                            double new_fx, double new_fy,
                                            double new_cx, double new_cy) const;

    // 运行期动态调整外参
    void setAngles(double pitch_deg, double roll_deg, double yaw_deg);
    void setHeight(double height_cm);
    void setZOffset(double z_offset_cm);
    void setDistanceMode(const std::string& mode);
    void setAlreadyUndistorted(bool already_undistorted);

    double getHeight() const { return height_cm_; }
    double getPitchDeg() const { return pitch_deg_; }
    double getRollDeg() const { return roll_deg_; }
    double getYawDeg() const { return yaw_deg_; }
    double getZOffset() const { return z_offset_cm_; }
    const std::string& getDistanceMode() const { return distance_mode_; }
    double getMaxDistance() const { return max_distance_cm_; }

private:
    GroundPointResult rayToGround(double xn, double yn) const;
    void updateRotationMatrix();

    std::shared_ptr<CameraIntrinsics> intrinsics_;
    std::shared_ptr<AppConfig> config_;

    double height_cm_;
    double pitch_deg_;
    double roll_deg_;
    double yaw_deg_;
    double z_offset_cm_;
    std::string distance_mode_;
    bool already_undistorted_;
    double max_distance_cm_;
    int img_width_;
    int img_height_;
    std::pair<int, int> imgx_range_;
    std::pair<int, int> imgy_range_;

    std::array<double, 9> R_c2w_;  // 3x3 行主序旋转矩阵
    bool is_initialized_;
};

#endif  // GROUND_DISTANCE_ESTIMATOR_H
