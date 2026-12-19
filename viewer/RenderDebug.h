#pragma once

#include "scene.h"
#include <chrono>
#include <cstdint>
#include <deque>

// 同一姿态、同一尺寸下也可能切换着色。只比较会影响当前像素的选项。
struct RenderSettings {
    ShaderMode mode;
    bool normal_map;
    bool shadow;

    bool operator==(const RenderSettings&) const = default;
    void apply(RenderOptions& opt) const {
        opt.mode = mode;
        opt.normal_map = normal_map;
        opt.shadow = shadow;
    }
};

class RenderDebug {
    ShaderMode base_;
    ShaderMode mode_;
    bool normal_map_;
    bool shadow_;
    bool has_normal_map_ = false;
    std::int64_t triangles_ = 0;

public:
    RenderDebug(const Scene& scene, const RenderOptions& opt)
        : base_(opt.mode), mode_(opt.mode), normal_map_(opt.normal_map), shadow_(opt.shadow) {
        // 场景在 prepare 后固定。只在启动时统计输入面数和可用法线贴图。
        for (const auto& model : scene.models()) {
            triangles_ += model.nfaces();
            for (int f = 0; !has_normal_map_ && f < model.nfaces(); ++f)
                has_normal_map_ = model.has_normal_map(f);
        }
        if (!triangles_) base_ = mode_ = ShaderMode::Wire;
    }

    std::int64_t triangles() const { return triangles_; }
    bool has_normal_map() const { return has_normal_map_; }
    RenderSettings settings() const {
        // 调试视图只暂时停用光照选项。回到 Phong 时恢复用户原来的选择。
        const bool lit = mode_ == ShaderMode::Phong;
        return {mode_, lit && normal_map_ && has_normal_map_, lit && shadow_};
    }

    // 1 到 7 直接选择视图，重复数字不改变画面。U/V 在调试视图和基础着色间切换。
    bool key(unsigned key) {
        if (!triangles_) return false;
        const auto toggle = [this](ShaderMode view) {
            mode_ = mode_ == view ? base_ : view;
        };
        const auto before = settings();
        switch (key) {
        case '1': base_ = mode_ = ShaderMode::Wire;    break;
        case '2': base_ = mode_ = ShaderMode::Flat;    break;
        case '3': base_ = mode_ = ShaderMode::Gouraud; break;
        case '4': base_ = mode_ = ShaderMode::Phong;   break;
        case '5': mode_ = ShaderMode::Depth;  break;
        case '6': mode_ = ShaderMode::UV;     break;
        case '7': mode_ = ShaderMode::Normal; break;
        case 'U': toggle(ShaderMode::UV);     break;
        case 'V': toggle(ShaderMode::Normal); break;
        case 'N':
            if (mode_ == ShaderMode::Phong && has_normal_map_) normal_map_ = !normal_map_;
            break;
        case 'L':
            if (mode_ == ShaderMode::Phong) shadow_ = !shadow_;
            break;
        default: return false;
        }
        return settings() != before;
    }

    const wchar_t* name() const {
        switch (mode_) {
        case ShaderMode::Wire:    return L"Wire";
        case ShaderMode::Flat:    return L"Flat";
        case ShaderMode::Gouraud: return L"Gouraud";
        case ShaderMode::Phong:   return L"Phong";
        case ShaderMode::Depth:   return L"Depth";
        case ShaderMode::UV:      return L"UV";
        case ShaderMode::Normal:  return L"Normal";
        }
        return L"?";
    }
};

// 事件驱动窗口没有固定刷新周期。用最近一秒内完成的新帧间隔估计 FPS，
// 保留跨越时间窗左边界的一个间隔。缓存重绘不计入样本。
class FrameRate {
    using Clock = std::chrono::steady_clock;
    std::deque<Clock::time_point> times_;
public:
    void reset() { times_.clear(); }
    void presented(Clock::time_point now) {
        times_.push_back(now);
        while (times_.size() > 2 && times_[1] <= now - std::chrono::seconds(1))
            times_.pop_front();
    }

    double fps() const {
        if (times_.size() < 2) return 0;
        const double elapsed = std::chrono::duration<double>(times_.back() - times_.front()).count();
        return elapsed > 0 ? static_cast<double>(times_.size() - 1) / elapsed : 0;
    }
};
