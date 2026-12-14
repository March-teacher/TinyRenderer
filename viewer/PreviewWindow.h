#pragma once

#include <string>

class Scene;
struct RenderOptions;

// 调用方持有已 prepare 的场景。函数在窗口关闭后返回，期间不转移场景所有权。
int run_preview(const Scene& scene, RenderOptions options, const std::wstring& title);
