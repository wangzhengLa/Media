#pragma once

#include <cstdint>
#include <vector>

// 本工程的模型编号：1 地面障碍物，2 高精度电线，3 家具。
enum ModelId {
    MODEL_GROUND = 1,
    MODEL_LINE = 2,
    MODEL_FURNITURE = 3,
};

// models.json config.postprocess_method_type
enum PostprocessMethodType {
    POSTPROCESS_YOLOV8 = 0,
    POSTPROCESS_YOLOV26 = 1,
    POSTPROCESS_LINE = 2,
};

struct BBox {
    float xmin = 0.0f;
    float ymin = 0.0f;
    float xmax = 0.0f;
    float ymax = 0.0f;
    int label = -1;
    float score = 0.0f;
};

struct BBoxFlag {
    BBox box;
    float flag = 0.0f;  // 1.0f 表示需要测距，沿用 AI 库返回值。
};

enum class DetectionType {
    BOX_DETECTION,
    POINT_DETECTION,
};

// 测距库公开结构：字段顺序、类型须与 libdistance_detection.so 保持一致。
struct CameraPoint {
    double x = 0.0;
    double y = 0.0;
    double z = 0.0;

    CameraPoint() = default;
    CameraPoint(double x_, double y_, double z_) : x(x_), y(y_), z(z_) {}
};

struct CameraCoordinates {
    CameraPoint bottom_left;
    CameraPoint bottom_right;

    CameraCoordinates() = default;
    CameraCoordinates(const CameraPoint &bottom_left_, const CameraPoint &bottom_right_)
        : bottom_left(bottom_left_), bottom_right(bottom_right_) {}
};

struct DetectionResult {
    BBoxFlag bbox_flag;             // 推理图像的像素框、类别、置信度和测距请求标志。
    double physical_distance = 0.0; // 物理距离，框检测为左右下角距离的平均值（cm）。
    double left_distance = 0.0;     // 左下角距离（cm）。
    double right_distance = 0.0;    // 右下角距离（cm）。
    double length = 0.0;            // 目标长度（cm）。
    CameraCoordinates camera_coords; // 左右下角相机坐标，x/y/z 均为 double，单位 cm。

    DetectionResult() = default;
    DetectionResult(const BBoxFlag &bbox_flag_) : bbox_flag(bbox_flag_) {}
    DetectionResult(const BBox &bbox_, float flag_) : bbox_flag{bbox_, flag_} {}

    bool shouldMeasureDistance() const {
        // 只表示请求测距；有效结果还需检查 physical_distance 有限且大于 0。
        return bbox_flag.flag == 1.0f;
    }
};

struct DetectionInput {
    DetectionType type = DetectionType::BOX_DETECTION;
    std::vector<DetectionResult> boxes;
};

struct InputParam {
    int core_id = 0;
    std::uint64_t frame_id = 0;
};

// 一微 NPU 的 int8 输出，布局是 NHWC。解码函数只读这块视图，不持有内存。
struct QuantTensor {
    const std::int8_t *data = nullptr;
    int height = 0;
    int width = 0;
    int channels = 0;
    float scale = 1.0f;
    int zero_point = 0;
};

// letterbox 把原图放进网络输入时的缩放和填充，解码后用它映回原图。
struct LetterboxGeometry {
    int origin_width = 0;
    int origin_height = 0;
    int pad_x = 0;
    int pad_y = 0;
    int resized_width = 0;
    int resized_height = 0;
};

inline constexpr int kFurnitureClassCount = 14;
inline constexpr int kGroundClassCount = 15;
inline constexpr int kLineClassCount = 1;
