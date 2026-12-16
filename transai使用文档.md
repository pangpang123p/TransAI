# TransAI 使用文档

> **划词即译 · 截图即译 · 跨平台 AI 翻译助手**
> 本文档对应 fork 版本（pangpang123p/TransAI），基于上游 abelxiaoxing/TransAI v1.0.0，
> 面向 Windows x64 便携版（含 Qt 运行库与 PP-OCR 离线 OCR 模型）。

---

## 目录

- [一、快捷键总表](#一快捷键总表)
- [二、功能总览](#二功能总览)
- [三、托盘菜单](#三托盘菜单)
- [四、命令行参数](#四命令行参数)
- [五、窗口行为](#五窗口行为)
- [六、设置页说明](#六设置页说明)
- [七、配置文件与数据位置](#七配置文件与数据位置)
- [八、已知限制](#八已知限制)
- [九、常见问题排查](#九常见问题排查)

---

## 一、快捷键总表

### 全局快捷键（任何应用中按下均生效，可在设置页修改）

| 快捷键 | 功能 | 配置键名 | 备注 |
|:---|:---|:---|:---|
| **Alt + R** | 打开 / 唤起主翻译窗口 | `showWindowShortCut` | 🔱 fork 新增功能 |
| **Alt + E** | 划词翻译 | `shortCut` | 读取当前焦点应用中选中的文本并翻译 |
| **Alt + D** | 截图翻译 | `screenshotShortCut` | 隐藏主窗口 → 框选屏幕区域 → OCR / 视觉模型翻译 |

> - 三个快捷键必须**互不相同**；重复绑定会被拒绝并提示冲突。
> - 在设置 → 全局快捷键卡片中，点击输入框后按下新组合键即可录制，`清除` 按钮可解绑。

### 窗口内快捷键 / 系统级按键

| 按键 | 功能 |
|:---|:---|
| **Esc** | 隐藏窗口（收进托盘） |
| **标题栏 ✕ / Alt + F4** | 隐藏到托盘（🔱 fork 修改：不再退出程序） |
| **点击窗口外部** | 自动隐藏（置顶或拖动窗口时不隐藏） |

### 真正退出

只有一种方式：**右键托盘图标 → Quit**。点击 ✕ / Esc / 点击窗口外都不会退出程序。

---

## 二、功能总览

| 功能 | 说明 |
|:---|:---|
| **划词翻译** | 在任意应用中选中文字，按 Alt+E 立即弹出流式译文。Windows 下优先通过 UI Automation（辅助功能）只读取词；控件不提供文本选区时（如 WPS 文档、部分自绘界面程序）自动模拟 Ctrl+C 取词并立即恢复原剪贴板内容 |
| **截图翻译** | 按 Alt+D 隐藏窗口后框选屏幕任意区域；三种识别模式：`auto`（按当前模型自动选择）/ `vision`（视觉大模型直接翻译）/ `ocr`（本地离线 OCR） |
| **手动输入翻译** | 主窗口输入框直接粘贴/输入文本，选择目标语言后翻译 |
| **流式输出** | 译文逐字实时显示（SSE 流式） |
| **多翻译后端** | ① OpenAI 兼容 API：OpenAI / DeepSeek / 通义等，支持自动发现可用模型；② Ollama 本地模型（免 API Key，数据不出本机） |
| **离线 OCR** | 内置 PP-OCRv3（RapidOCR / ncnn），约 13 MB 模型随包分发，无需联网即可识别截图文字；OpenMP 4 线程并行推理 |
| **翻译历史** | 自动保存最近 **100 条**（本地 JSON），重复内容直接命中缓存不发请求 |
| **界面语言** | 简体中文 / English 随时切换，立即生效无需重启 |
| **系统托盘** | 常驻托盘，左键点击唤出窗口，右键菜单见下节 |
| **单实例** | 重复启动不会开第二个进程，命令自动转发给运行中的实例 |
| **开机自启**（本机已配置） | 注册表 `HKCU\...\Run\TransAI`，开机以 `--background` 静默驻留托盘 |

### 目标语言列表

`Auto（自动）`、`简体中文`、`繁体中文`、`English`、`Japanese`、`German`、`Korean`、`Español`、`français`

> **Auto 规则**：输入为中日韩文本 → 译成 English；其他文本 → 译成 简体中文。

---

## 三、托盘菜单

右键任务栏托盘中的 TransAI 图标：

| 菜单项 | 功能 |
|:---|:---|
| **Translate selection**（划词翻译） | 等同按全局划词快捷键 |
| **Translate screenshot**（截图翻译） | 等同按全局截图快捷键 |
| **Show**（显示） | 唤出主窗口 |
| **Quit**（退出） | **唯一真正的退出方式**（保存设置后完全退出） |

左键单击托盘图标 = 显示主窗口。

---

## 四、命令行参数

```
TransAI.exe [选项]
```

| 参数 | 说明 |
|:---|:---|
| （无参数） | 启动并显示主窗口；若已有实例运行，则转发"显示窗口"命令后退出 |
| `--background` | 启动后隐藏到托盘（开机自启即用此参数）；已有实例运行时仅探测存活后退出 |
| `--translate-selection` | 触发一次划词翻译（已有实例运行时转发给它执行） |
| `--translate-screenshot` | 触发一次截图翻译（同上） |
| `--version` | 显示程序版本 |
| `--help` | 显示帮助 |

> 💡 Wayland/Linux 用户可把 `TransAI --translate-selection` 绑定到系统快捷键；
> Windows 下全局快捷键由程序内部注册，一般无需使用命令行方式。

---

## 五、窗口行为

| 行为 | 说明 |
|:---|:---|
| 显示 | Alt+R / 托盘左键 / 托盘菜单 Show / 直接再次启动 exe |
| 隐藏 | Esc、标题栏 ✕、Alt+F4、点击窗口外部 |
| 自动隐藏规则 | Windows 下窗口失去焦点即视为"点击外部"而隐藏；置顶模式或拖动窗口时不会隐藏 |
| 窗口尺寸 | 自动记忆上次大小（`windowWidth` / `windowHeight`），越界值自动回退默认 |
| 截图防自摄 | 截图前先隐藏主窗口，避免把窗口本身拍进图里 |

---

## 六、设置页说明

### 1. 翻译后端（Provider）

| 字段 | 说明 |
|:---|:---|
| OpenAI 兼容 API | `openaiApiServer`（默认 `https://api.openai.com`，可改为 DeepSeek / 通义等兼容地址）+ `openaiApiKey` + `openaiModel` |
| Ollama | `ollamaApiServer`（默认 `http://localhost:11434`）+ `ollamaModel`，无需 API Key |
| 模型自动发现 | 支持"检测模型"按钮从服务端拉取可用模型列表 |

> 🔐 Windows 下 API Key 使用 **DPAPI（CryptProtectData）加密**存于 `secrets.dat`，
> 与用户账户绑定，配置文件被盗也无法解出密钥。

### 2. 全局快捷键

三个录制器：划词 / 截图 / 打开窗口（🔱 fork 新增）。支持录制新组合键、清除绑定、冲突提示。

Windows 下划词录制器下方还有 **取词方式**（`selectionCaptureMode`）：

| 取值 | 说明 |
|:---|:---|
| `auto`（默认） | 先用 UI Automation 只读读取焦点控件的文本选区；控件不提供文本选区时，向焦点应用发送 Ctrl+C，读取剪贴板变化后立即恢复原内容 |
| `accessibility` | 只用辅助功能读取，绝不发送按键、不改剪贴板；不支持的控件会提示"当前控件不支持通过 Windows 辅助功能读取选中文本" |
| `copy` | 总是模拟 Ctrl+C（某些应用虽有辅助功能接口但取词慢或不准时使用） |

### 3. 界面语言

简体中文 / English，切换立即生效。

### 4. 截图翻译

| 设置 | 配置键 | 说明 |
|:---|:---|:---|
| 识别模式 | `screenshotTranslateMode` | `auto`（默认）/ `vision` / `ocr` |
| 视觉模型 | `screenshotVisionModel` | 留空 = 跟随当前翻译模型 |
| 图片最大宽度 | `screenshotMaxImageWidth` | 发送前缩放，节省 token |
| JPEG 质量 | `screenshotJpegQuality` | 压缩质量 |

> `ocr` 模式无后端也能用（离线）；`auto` 在模型支持图片输入时优先视觉模型。

---

## 七、配置文件与数据位置（Windows）

| 内容 | 路径 |
|:---|:---|
| 主配置 | `C:\Users\<用户>\AppData\Local\TransAI\config.json` |
| API Key 加密存储 | `C:\Users\<用户>\AppData\Local\TransAI\secrets.dat`（DPAPI） |
| 翻译历史 | `C:\Users\<用户>\AppData\Local\TransAI\history.json`（上限 100 条） |
| OCR 模型 | 安装目录下 `ocr\models\`（5 个文件，随包分发） |
| 开机自启 | 注册表 `HKCU\Software\Microsoft\Windows\CurrentVersion\Run` 键名 `TransAI` |

### config.json 主要键一览

| 键名 | 含义 |
|:---|:---|
| `configVersion` | 配置格式版本（当前 2） |
| `provider` | `openai` / `ollama` |
| `shortCut` | 划词翻译快捷键（默认 `Alt+E`） |
| `screenshotShortCut` | 截图翻译快捷键（默认 `Alt+D`） |
| `showWindowShortCut` | 打开窗口快捷键（默认 `Alt+R`，🔱 fork 新增） |
| `openaiApiServer` / `openaiModel` / `ollamaApiServer` / `ollamaModel` | 后端地址与模型 |
| `screenshotTranslateMode` | `auto` / `vision` / `ocr` |
| `selectionCaptureMode` | Windows 划词取词方式：`auto` / `accessibility` / `copy`（默认 `auto`） |
| `screenshotMaxImageWidth` / `screenshotJpegQuality` | 截图图片压缩参数 |
| `targetLanguage` | 目标语言 |
| `displayLanguage` | 界面语言（`zh-CN` / `en`） |
| `windowWidth` / `windowHeight` | 记忆的窗口尺寸 |

> 手改配置前请先退出程序（托盘 → Quit），否则退出时可能被内存中的设置覆盖。

---

## 八、已知限制

1. **密码框不取词**：UI Automation 会拒绝读取密码控件的选区，模拟复制同样跳过密码框（安全设计）。
2. **个别应用需要模拟复制**：WPS 文档、部分自绘界面程序、老式 Win32 编辑框等不向 UI Automation 暴露文本选区（TextPattern），默认的 `auto` 模式会改用 Ctrl+C 取词并恢复原剪贴板；若不希望程序发送按键，把取词方式改为 `accessibility`，此时这些应用会提示"当前控件不支持通过 Windows 辅助功能读取选中文本"，可改用 Alt+D 截图翻译。
3. **模拟复制的副作用**：Windows 剪贴板历史（Win+V）或第三方剪贴板工具会记录这次复制；以管理员身份运行的应用会屏蔽模拟按键，取不到词时请改用截图翻译。
4. **OCR 识别范围**：仅支持水平文字（轴对齐文本框），不支持旋转/竖排文字与角度分类器。
5. **快捷键占用**：若其他软件已占用相同组合键，注册会失败并在设置页显示原因；换一个组合键即可。
6. **SmartScreen 提示**：程序未做代码签名，首次运行可能被 Windows 拦截，点"更多信息 → 仍要运行"。

---

## 九、常见问题排查

| 现象 | 处理 |
|:---|:---|
| 快捷键无反应 | ① 检查设置页快捷键是否注册成功（有错误会显示在录制器下方）；② 换组合键避免与其他软件冲突；③ 确认程序在运行（托盘有图标） |
| 划词提示"当前控件不支持通过 Windows 辅助功能读取选中文本" | 取词方式为 `accessibility`（只读）而目标应用（如 WPS）不提供辅助功能选区：改回 `auto` 让程序模拟 Ctrl+C，或改用截图翻译 |
| 浏览器 / Electron 应用首次划词慢半拍 | Chromium 系应用按需构建无障碍树，首次查询会先返回占位窗口；程序会自动等待（最长约 2 秒）再取词，属正常现象 |
| 划词提示"未检测到选中文本" | 确认目标应用里确实选中了文字且焦点在该应用；以管理员身份运行的应用无法被取词 |
| 截图翻译无结果 | 检查后端是否配置（vision 模式需要支持图片输入的模型）；或把模式切到 `ocr` 用离线识别 |
| 翻译报 401/403 | API Key 错误或过期；重新在设置页填写 |
| 无法连接后端 | 检查 API 地址是否正确、是否需要代理；Ollama 需确认服务已启动（`http://localhost:11434`） |
| 误退出后想恢复自启状态 | 直接运行 `TransAI.exe --background`，或重启电脑（自启项仍在） |
| 程序完全退出 | 右键托盘 → Quit 是唯一退出方式；再次运行 exe 即可重新驻留 |

---

## 附：本 fork 与上游的差异

| 改动 | 提交 |
|:---|:---|
| 新增 Show Window 全局快捷键（`showWindow` action + 设置页第三个录制器） | `ee8578d` |
| 标题栏 ✕ / Alt+F4 隐藏到托盘而非退出；仅托盘 Quit 真退出 | `0d8f54f` |
| README 增加 fork 说明章节 | `6d8ab5d` |

构建环境：Qt 6.9.3 MinGW 64-bit + Ninja + PP-OCRv3 (ncnn 20260526)；
Windows 包由 `scripts/windows-mingw-publish.ps1` 打包并通过 `verify-windows-archive.ps1` 校验。

*文档生成于 fork v1.0.0-windows 构建版本。*
