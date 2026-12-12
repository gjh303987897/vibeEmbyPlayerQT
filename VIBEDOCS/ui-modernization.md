# UI 现代化优化记录

## 桌面媒体界面更新

`qml/Main.qml` 中的 `themePalette` 集中定义控件尺寸、面板圆角、标题字号和交互配色。字体沿用用户选定的 `interfaceFont`。以下约定优先于后文的历史记录。

- `ModernButton` 默认高度 38、圆角 10。`accent` 用暖橙色底和深色文字表示主操作，`danger` 用红色文字和浅红底表示危险操作。禁用时两种操作都使用中性底色。
- `DialogAction` 从 `DialogButtonBox.buttonRole` 读取按钮角色，按应用语言显示确认、保存和取消。删除弹窗通过 `ModernDialog.destructive` 显示“删除”。
- `FieldSurface` 为输入框、下拉框和数字框提供悬停和焦点描边。`ModernSpinBox` 为两侧的 `StepButton` 预留点击区域，中间的输入框负责编辑数值。
- `ModernComboBox` 用勾号标记 `currentIndex`，背景跟随 `highlightedIndex`。方向键浏览长列表时滚动跟随高亮，Esc 关闭弹层并保留原值。截断的文字可悬停查看。
- `ModernSwitch` 用于即时生效的开关，滑块跟随 `visualPosition` 拖动。只有行标题的开关用 `Accessible.name` 关联标签。多选场景使用 `ModernCheckBox`。
- 验证时覆盖深色中文和浅色英文，检查 980 × 640 窗口、添加服务、外观设置、链接播放和定时策略。时间加减键应各自修改数值，切换语言后弹窗按钮跟随应用语言。

- 服务卡片保留品牌光晕和扫光。悬停时以 180 ms 平滑放大到 1.025 倍，状态用彩色圆点配合高对比度文字。
- 现代首页的白字落在深色渐变上，底边过渡到当前主题背景。传统首页复用海报焦点描边。
- 详情页用双向渐变衬托标题和简介。缺少背景图时用主题色渐变填充。
- 播放器在两种布局中都使用深色半透明面板，沿用原有独立窗口及控制区尺寸。
- 设置页保留平面分组和滑动导航，分类切换时回到顶部。布局选择器见 [分段选择控件](OptionSegmentedControl.md)。

## 优化目标

提升 vibeEmbyPlayerQT 界面的现代感和流畅性，改善用户体验。

## 已完成优化

### 1. 页面过渡动画升级

**位置**: `qml/Main.qml` - pageEnterAnimation

**改进内容**:
- 将缓动曲线从 `Easing.OutQuint` 改为 `Easing.OutBack`
- 添加弹性回弹效果 (`easing.overshoot: 1.0`)
- 保持原有动画时长 280ms

**效果**:
- 页面切换更有弹性和活力
- 更符合现代 Material Design 动效规范
- 视觉反馈更明显

**代码变更**:
```qml
// 之前
NumberAnimation {
    target: pageTransitionOffset
    properties: "x,y"
    to: 0
    duration: pageStack.slideDuration
    easing.type: Easing.OutQuint  // 平滑减速
}

// 之后
NumberAnimation {
    target: pageTransitionOffset
    properties: "x,y"
    to: 0
    duration: pageStack.slideDuration
    easing.type: Easing.OutBack     // 带回弹的减速
    easing.overshoot: 1.0           // 回弹幅度
}
```

---

### 2. ServiceCard 阴影效果

**位置**: `qml/Main.qml` - ServiceCard component

**改进内容**:
- 使用 `MultiEffect` 添加 GPU 加速阴影
- 实现双态阴影：普通态和强调态（悬停/拖拽）
- 阴影随交互状态动态变化

**效果**:
- 卡片具有明显的层次感和深度
- 悬停时阴影加深，提升视觉反馈
- GPU 渲染保证性能

**代码变更**:
```qml
component ServiceCard: Rectangle {
    // ... 其他属性 ...
    
    layer.enabled: true
    layer.effect: MultiEffect {
        shadowEnabled: true
        shadowBlur: card.emphasized ? 1.0 : 0.7
        shadowOpacity: card.emphasized ? 0.35 : 0.20
        shadowVerticalOffset: card.emphasized ? 8 : 4
        shadowHorizontalOffset: 0
        shadowColor: "#000000"
    }
}
```

**参数说明**:
- **普通态**: 模糊0.7, 透明度20%, 垂直偏移4px
- **强调态**: 模糊1.0, 透明度35%, 垂直偏移8px
- 阴影随 `emphasized` 属性（悬停/拖拽）自动过渡

---

## 优化原则

1. **渐进式改进**: 不破坏现有功能，仅增强视觉效果
2. **性能优先**: 使用 GPU 加速（MultiEffect），避免性能回退
3. **一致性**: 保持现有设计语言，只提升现代感
4. **可逆性**: 所有改动都可轻松回滚

---

## 技术细节

### MultiEffect vs DropShadow

选择 `MultiEffect` 的原因：
- Qt 6.x 推荐的 GPU 加速特效
- 比 Qt5Compat 的 DropShadow 性能更好
- 支持多种效果组合（阴影、模糊、发光等）
- 已在项目中使用（RoundedCoverImage 重构）

### 动画缓动曲线

| 缓动类型 | 特点 | 适用场景 |
|---------|------|---------|
| `Easing.OutQuint` | 平滑减速 | 传统动画 |
| `Easing.OutBack` | 带回弹减速 | 现代交互 |
| `Easing.OutCubic` | 快速减速 | 快速反馈 |

---

## 视觉效果对比

### 页面切换
- **之前**: 线性滑入，略显呆板
- **之后**: 弹性滑入，更有活力

### ServiceCard
- **之前**: 平面卡片，层次不明显
- **之后**: 带阴影的卡片，悬停时阴影加深

---

## 后续优化建议

### 短期（可选）
1. 为其他卡片组件添加阴影（如媒体卡片）
2. 统一所有按钮的悬停动画
3. 为列表滚动添加惯性感

### 中期（需求驱动）
1. 创建统一的动画系统（ModernTransitions.qml）
2. 实现主题切换动画
3. 添加骨架屏加载效果

### 长期（架构级）
1. 建立完整的设计系统（ModernTheme.qml）
2. 组件库标准化（ModernCard、ModernButton）
3. 动画性能监控和自适应降级

---

## 兼容性说明

- **Qt 版本**: 需要 Qt 6.2+ (MultiEffect)
- **平台**: Windows / macOS / Linux
- **性能影响**: GPU 加速，几乎无性能损耗
- **向后兼容**: 保持所有现有功能

---

## 测试建议

1. **视觉测试**:
   - 在不同分辨率下检查阴影效果
   - 验证页面切换动画的流畅性
   - 测试深色/浅色主题下的效果

2. **性能测试**:
   - 监控 GPU 使用率
   - 检查大量卡片时的帧率
   - 验证低端设备的表现

3. **交互测试**:
   - ServiceCard 的悬停效果
   - 拖拽时的阴影变化
   - 页面切换的响应速度

---

## 相关文件

- `qml/Main.qml` - 主文件，包含 ServiceCard 和页面动画
- `VIBEDOCS/performance-optimization.md` - 性能优化文档
- `AGENTS.md` - 项目开发规范

---

## 更新记录

| 日期 | 内容 | 提交 |
|-----|------|------|
| 2025-01-XX | ServiceCard 阴影效果 + 页面动画升级 | 待提交 |
