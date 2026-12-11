#pragma once

namespace omg {
enum class WindowEvent { close, resize, minimize, restore, toggleScene, focusLost, focusGained };
enum class ApplicationEvent { initialized, started, stopping };
enum class RuntimeEvent { paused, resumed };
enum class SceneEvent { activated, deactivated };
enum class ResourceEvent { loaded, failed, unloaded };
} // namespace omg
