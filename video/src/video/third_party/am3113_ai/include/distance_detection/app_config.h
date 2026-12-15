#ifndef APP_CONFIG_H
#define APP_CONFIG_H

#include <string>
#include <utility>
#include <vector>
#include "simple_json.h"

class AppConfig {
public:
    AppConfig();
    AppConfig(const std::string& json_file_path);

    bool loadFromJson(const std::string& json_file_path);

    // 保留原 am3113_pixel_to_physical 对外字段
    std::string size_ranges_config;
    std::string distance_table_path;
    std::string calib_intrix_path;

    std::pair<int, int> imgx_range;
    std::pair<int, int> imgy_range;
    int X_MIN;
    int X_MAX;
    int Y_MIN;
    int Y_MAX;

    std::vector<std::string> class_names;

    int window_size;
    double max_z_diff_threshold;
    double pixel_gap_threshold;

    int getTableWidth() const;
    int getTableHeight() const;

    // 地面几何测距扩展参数（带默认值，可从 app_config.json 读取）
    int img_width;
    int img_height;
    double camera_height_cm;
    double camera_pitch_deg;
    double camera_roll_deg;
    double camera_yaw_deg;
    double camera_z_offset_cm;
    std::string distance_mode;
    bool already_undistorted;
    double max_distance_cm;
};

#endif  // APP_CONFIG_H
