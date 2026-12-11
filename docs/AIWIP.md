# 大模型接入（预留）

引擎不内置任何模型调用，**也不会把 API Key 写进仓库**。
下面是把大模型接进 Gen3 的推荐路径，接口已经留好。

## 预留的接入点

| 需求 | 落点 | 说明 |
| --- | --- | --- |
| NPC 对白 / 战斗吐槽 | `game/*.c` 里的 `ftext_t` 文本池 | C 侧只认"字符串 + 位置"，由 Kotlin 侧异步拉取后通过 JNI 回填 |
| 动态关卡生成 | `world.json` 同构的 JSON | 引擎的 JSON 解析器可直接吃模型返回的波次表 |
| 运行时调参（难度曲线） | `k_engine_set_quality` / `EDEF[]` | 建议在 Kotlin 侧做决策，C 侧只执行 |

## 推荐调用位置

**Kotlin 侧**（`GameActivity` 或独立 `AiDirector`），原因：

1. 网络与 TLS 交给系统栈，不往 native 里塞 HTTP 库；
2. 失败/dialog 可以走 Android 的线程与协程，不阻塞渲染线程；
3. Key 放 `local.properties` → `BuildConfig` 或后端代理，**不进 Git**。

```kotlin
// 伪代码：只在本地开发时读取，不要提交 key
val key = BuildConfig.AI_KEY            // 由 gradle 从 local.properties 注入
val body = """{"model":"deepseek-v4.1-flash-1017","messages":[...]}"""
```

## 安全约定

- 仓库**不包含**任何真实 Key（`.gitignore` 已忽略 `local.properties`）。
- 正式发行版改为走自己的服务端代理，客户端不持有长期 Key。
- 模型输出必须当作不可信输入：长度截断、字符白名单（当前位图字体只有 ASCII 大写字形）。

## 下一步

1. `AiDirector.kt`：每波结束前请求一次"下一波配置"，解析成 `world.json` 同构结构；
2. JNI 增加 `nativePushWaveJson(String)`，C 侧复用 `load_world` 的解析路径；
3. 对白走 `ftext_t`，限制 24 字符、0.85 s 生命周期，避免遮挡战斗。