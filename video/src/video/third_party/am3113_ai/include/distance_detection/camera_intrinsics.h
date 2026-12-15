#ifndef CAMERA_INTRINSICS_H
#define CAMERA_INTRINSICS_H

#include <memory>
#include <string>
#include <tuple>
#include <vector>
#include "logger.h"
#include "simple_json.h"

#ifdef HAVE_YAML_CPP
#include <yaml-cpp/yaml.h>
#endif

class CameraIntrinsics {
private:
    double fx_;
    double fy_;
    double cx_;
    double cy_;

    double k1_;
    double k2_;
    double p1_;
    double p2_;
    double k3_;

    std::vector<double> distortion_coeffs_;

    int image_width_;
    int image_height_;
    bool is_initialized_;

#ifdef HAVE_YAML_CPP
    bool loadFromYamlNode(const YAML::Node& node);
#endif
    bool loadFromJsonNode(const SimpleJson& json);

public:
    CameraIntrinsics();

    bool loadFromYamlFile(const std::string& yaml_file);
    bool loadFromJsonFile(const std::string& json_file);

    void setIntrinsics(double fx, double fy, double cx, double cy,
                       double k1 = 0.0, double k2 = 0.0,
                       double p1 = 0.0, double p2 = 0.0,
                       double k3 = 0.0,
                       int image_width = 1280, int image_height = 720);

    bool isInitialized() const { return is_initialized_; }

    double getFx() const { return fx_; }
    double getFy() const { return fy_; }
    double getCx() const { return cx_; }
    double getCy() const { return cy_; }

    double getK1() const { return k1_; }
    double getK2() const { return k2_; }
    double getP1() const { return p1_; }
    double getP2() const { return p2_; }
    double getK3() const { return k3_; }

    int getImageWidth() const { return image_width_; }
    int getImageHeight() const { return image_height_; }
    const std::vector<double>& getDistortionCoeffs() const { return distortion_coeffs_; }

    // 保留原对外接口签名
    std::tuple<double, double, double> pixelToCamera(int pixel_x, int pixel_y, double depth) const;

    // 内部纯 C++ 去畸变接口（与 OpenCV cv::undistortPoints 一致）
    bool undistortToNormalized(double u, double v,
                               double& xn, double& yn,
                               int img_w = 0, int img_h = 0,
                               bool already_undistorted = false,
                               int max_iters = 20) const;
};

#endif  // CAMERA_INTRINSICS_H
