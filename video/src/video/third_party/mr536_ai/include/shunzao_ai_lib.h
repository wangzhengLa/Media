#pragma once

#include "data_type.h"

#include <vector>

// AM3113 / MR536 共用的 C++ 接口（C++17）。
// 同一 handle 的调用须串行执行，释放前须等待当前调用结束。

// config_json 是配置的 JSON 文本，不是文件路径；相对模型路径以工作目录为基准。
// model_path_override 为 nullptr 或空串时使用配置路径，否则只覆盖家具模型（id = 3）。
// 输入宽高覆盖值 <= 0 时沿用模型尺寸。没有模型成功加载时返回 nullptr。
void *shunzao_ai_init_from_config_interface(const char *config_json,
                                            const char *model_path_override,
                                            int input_width_override,
                                            int input_height_override);

// rgb 为原尺寸、连续 RGB888：每行 width * 3 字节，总计 width * height * 3 字节。
// 同步调用；库不修改、释放或保留输入指针，返回前调用方须保持数据有效。
// 无需预先缩放或减 128。model_id 使用 ModelId；返回框坐标已映回原图。
// 保留检测器的测距标志：ymax > ymax_th 时 flag 为 1.0f，否则为 0.0f。
// 无检测结果、参数无效、模型未加载或推理失败时均返回空 vector。
std::vector<BBoxFlag> shunzao_ai_run_interface(void *handle, const std::uint8_t *rgb,
                                              int width, int height, int model_id);

// 打印累计平均预处理、推理、后处理耗时（ms）；handle 为 nullptr 时不执行操作。
void shunzao_ai_get_time(void *handle);

// 释放初始化返回的 handle；允许传入 nullptr，释放后不得再次使用该 handle。
void shunzao_ai_deinit_interface(void *handle);
