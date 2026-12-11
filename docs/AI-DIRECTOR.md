# AI DIRECTOR —— 大模型驱动的关卡编剧

引擎本身不联网。**大模型只在 Kotlin 侧调用**，产物是一份被严格校验过的波次表，
再通过 JNI 注入给 C 引擎解析。整条链路失败时自动回落到 `assets/world.json`。

```
[Material UI] 点「大模型生成关卡」
      │
      ├─ AiDirector.generate()            Kotlin · 单线程池，不阻塞 UI / 渲染线程
      │     POST {AI_BASE}/chat/completions
      │     model = deepseek-v4.1-flash-1017
      │
      ├─ normalize(raw)                   本地校验 + 规范化
      │     括号配对抠 JSON → 白名单校验 → 重新序列化
      │     校验失败 = 丢弃，绝不把脏数据交给引擎
      │
      ├─ SettingsStore.setAiWorld()       存 SharedPreferences
      │
      └─ NativeBridge.setAiWorld(json)    JNI → k_engine_set_ai_world()
            │
            └─ load_world()               C 侧再解析一次，成功则 HUD 显示 AI 徽标
```

## 为什么放在"引擎之后"

| 关注点 | 做法 |
| --- | --- |
| 渲染帧预算 | 网络请求在独立线程池，渲染线程与逻辑步完全不感知 |
| 数据可信度 | 模型输出必须过本地白名单（`count` 1–20、`types` ∈ {0,1,2}、最多 16 波） |
| 失败可见 | 失败只改一行 UI 状态文本，旧关卡保留，游戏照常可玩 |
| 密钥安全 | Key 存在 SharedPreferences 或构建期注入，**不进仓库、不进 Git 历史** |

## 配置方式

优先级：`环境变量` > `kuro.ai.properties`（本地，已 gitignore） > 内置默认值。

```properties
# kuro.ai.properties（不要提交）
KURO_AI_BASE=https://discovery-api.intern-ai.org.cn/v1
KURO_AI_MODEL=deepseek-v4.1-flash-1017
KURO_AI_KEY=sk-...
```

CI 上可用仓库 Secrets：`KURO_AI_KEY` / `KURO_AI_BASE` / `KURO_AI_MODEL`。
没配 Key 也能装能玩：AI 卡片会提示「未配置」，长按按钮可随时在 App 内粘贴 Key。

## 模型输出契约

```json
{"waves":[{"count":4,"types":[0]},{"count":6,"types":[0,1]},{"count":9,"types":[0,1,2]}]}
```

- `waves` 8 项，`count` 3–14 递增，`types` 中 0=刀兵 1=弓手 2=重锤
- 模型是"推理型"（返回 `reasoning_content`），因此 `max_tokens` 给到 3000，
  正文被截断时会从思维链里做括号配对提取 JSON 兜底
