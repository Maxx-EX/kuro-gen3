package dev.kuro.gen3

import android.content.Context
import android.util.Log
import org.json.JSONArray
import org.json.JSONObject
import java.io.BufferedReader
import java.io.InputStreamReader
import java.net.HttpURLConnection
import java.net.URL
import java.util.concurrent.Executors

/**
 * AI DIRECTOR —— 引擎之上的"关卡编剧"。
 *
 * 设计要点：
 *  1. 大模型只在 **Kotlin 侧**调用，产物是一份严格的 JSON 波次表；
 *  2. JSON 必须通过本地校验（长度 / 数值范围 / 类型白名单）才会被交给 C 引擎，
 *     引擎侧再解析一次，任何一步失败都回落到 assets/world.json；
 *  3. 网络请求在单线程池里跑，绝不阻塞 UI 与渲染线程。
 */
object AiDirector {

    private const val TAG = "KURO-AI"
    private val pool = Executors.newSingleThreadExecutor { r ->
        Thread(r, "kuro-ai").apply { isDaemon = true }
    }

    /** 大模型能选择的敌兵类型（与 C 侧 EN_GRUNT / EN_ARCHER / EN_BRUTE 一一对应） */
    private val TYPE_NAMES = arrayOf("刀兵", "弓手", "重锤")

    private const val SYSTEM_PROMPT =
        "你是硬核横版动作游戏《残响 RESIDUE》的关卡编剧。玩家用一把太刀清场，容错极低。" +
            "你只负责设计波次表，输出必须是 JSON，不要任何解释、不要 markdown 代码块。"

    fun buildPrompt(hint: String): String = buildString {
        append("为本局设计 8 个递进波次。\n")
        append("只输出一个 JSON 对象，格式严格如下：\n")
        append("{\"waves\":[{\"count\":4,\"types\":[0]},{\"count\":5,\"types\":[0]}, ...]}\n")
        append("规则：\n")
        append("1) waves 恰好 8 项；\n")
        append("2) count 为 3~14 的整数，整体随波次递增；\n")
        append("3) types 是 1~3 个整数，取值 0=刀兵、1=弓手、2=重锤；\n")
        append("4) 第 1 波只能出现 0；第 4 波起可出现 1；第 6 波起可出现 2；\n")
        append("5) 难度曲线要有节奏：中段留一波低压喘息，末波是全剧最高压。\n")
        if (hint.isNotBlank()) append("额外要求：").append(hint.trim()).append('\n')
    }

    /** 调用大模型并返回"已校验"的 JSON 文本；失败抛出带可读信息的异常。 */
    fun generate(ctx: Context, hint: String, cb: (Result<String>) -> Unit) {
        val key = SettingsStore.aiKey(ctx)
        if (key.isBlank()) {
            cb(Result.failure(IllegalStateException("未配置 API Key")))
            return
        }
        val base = SettingsStore.aiBase(ctx).trimEnd('/')
        val model = SettingsStore.aiModel(ctx)
        pool.execute {
            val r = runCatching { request(base, model, key, buildPrompt(hint)) }
                .mapCatching { normalize(it) }
            r.onSuccess { Log.i(TAG, "AI 关卡就绪: $it") }
                .onFailure { Log.w(TAG, "AI 生成失败", it) }
            cb(r)
        }
    }

    /* ---------------- 网络 ---------------- */

    private fun request(base: String, model: String, key: String, prompt: String): String {
        val body = JSONObject().apply {
            put("model", model)
            put("temperature", 1.0)
            put("max_tokens", 3000)
            put("messages", JSONArray().apply {
                put(JSONObject().put("role", "system").put("content", SYSTEM_PROMPT))
                put(JSONObject().put("role", "user").put("content", prompt))
            })
        }.toString()

        val conn = (URL("$base/chat/completions").openConnection() as HttpURLConnection).apply {
            requestMethod = "POST"
            connectTimeout = 15_000
            readTimeout = 70_000
            doOutput = true
            setRequestProperty("Content-Type", "application/json; charset=utf-8")
            setRequestProperty("Authorization", "Bearer $key")
        }
        try {
            conn.outputStream.use { it.write(body.toByteArray(Charsets.UTF_8)) }
            val code = conn.responseCode
            val stream = if (code in 200..299) conn.inputStream else conn.errorStream
            val text = BufferedReader(InputStreamReader(stream ?: return "", Charsets.UTF_8))
                .use { it.readText() }
            if (code !in 200..299) {
                throw IllegalStateException("HTTP $code：${text.take(160)}")
            }
            val json = JSONObject(text)
            val choices = json.optJSONArray("choices")
                ?: throw IllegalStateException("响应缺少 choices")
            if (choices.length() == 0) throw IllegalStateException("响应 choices 为空")
            val msg = choices.getJSONObject(0).optJSONObject("message")
            var content = msg?.optString("content").orEmpty()
            if (content.isBlank()) {
                // 该模型是"推理型"：若正文被 token 上限吃掉，就从思维链里抠 JSON
                content = msg?.optString("reasoning_content").orEmpty()
            }
            if (content.isBlank()) throw IllegalStateException("模型返回空内容")
            return content
        } finally {
            conn.disconnect()
        }
    }

    /* ---------------- 校验 ---------------- */

    /** 从任意文本里抠出第一个完整的 {"waves":[...]} 片段（做括号配对，忽略字符串内的括号）。 */
    private fun extractWaves(raw: String): String {
        var from = 0
        while (true) {
            val hit = raw.indexOf("\"waves\"", from)
            if (hit < 0) break
            var start = raw.lastIndexOf('{', hit)
            // 往前找到真正的对象起始（跳过形如 {"a":{"waves": 的嵌套情况先不处理）
            while (start >= 0) {
                val candidate = sliceBalanced(raw, start)
                if (candidate != null) {
                    if (runCatching { JSONObject(candidate).has("waves") }.getOrDefault(false)) return candidate
                }
                start = if (start > 0) raw.lastIndexOf('{', start - 1) else -1
            }
            from = hit + 6
        }
        // 退化：整体当作 JSON
        val a = raw.indexOf('{')
        val b = raw.lastIndexOf('}')
        if (a >= 0 && b > a) return raw.substring(a, b + 1)
        throw IllegalStateException("模型输出里找不到 waves")
    }

    private fun sliceBalanced(s: String, start: Int): String? {
        var depth = 0
        var inStr = false
        var esc = false
        for (i in start until s.length) {
            val c = s[i]
            if (inStr) {
                when {
                    esc -> esc = false
                    c == '\\' -> esc = true
                    c == '"' -> inStr = false
                }
                continue
            }
            when (c) {
                '"' -> inStr = true
                '{' -> depth++
                '}' -> {
                    depth--
                    if (depth == 0) return s.substring(start, i + 1)
                }
            }
        }
        return null
    }

    /** 从模型输出里抠出 JSON、逐条校验、并重新序列化成引擎吃的规范格式。 */
    fun normalize(raw: String): String {
        val obj = runCatching { JSONObject(extractWaves(raw)) }
            .getOrElse { throw IllegalStateException("JSON 解析失败") }

        val waves = obj.optJSONArray("waves") ?: throw IllegalStateException("缺少 waves")
        if (waves.length() == 0) throw IllegalStateException("waves 为空")

        val out = JSONArray()
        val n = minOf(waves.length(), 16)
        for (i in 0 until n) {
            val w = waves.optJSONObject(i) ?: continue
            val rawCount = w.optInt("count", 4)
            val count = rawCount.coerceIn(1, 20)
            val typesArr = w.optJSONArray("types") ?: JSONArray().put(0)
            val types = JSONArray()
            for (k in 0 until minOf(typesArr.length(), 3)) {
                val t = typesArr.optInt(k, 0)
                // 白名单：只允许 0/1/2，其它一律按 0 处理
                types.put(if (t in 0..2) t else 0)
            }
            if (types.length() == 0) types.put(0)
            out.put(JSONObject().put("count", count).put("types", types))
        }
        if (out.length() == 0) throw IllegalStateException("没有可用的波次")

        return JSONObject().put("waves", out).toString()
    }

    /** 给 UI 用的可读摘要，例如 "8 波 · 共 62 敌 · 重锤×3 波" */
    fun summarize(json: String): String {
        return runCatching {
            val waves = JSONObject(json).getJSONArray("waves")
            var total = 0
            var brute = 0
            var archer = 0
            for (i in 0 until waves.length()) {
                val w = waves.getJSONObject(i)
                total += w.optInt("count", 0)
                val ts = w.optJSONArray("types") ?: continue
                for (k in 0 until ts.length()) {
                    when (ts.optInt(k, 0)) {
                        1 -> archer++
                        2 -> brute++
                    }
                }
            }
            "${waves.length()} 波 · 共 $total 敌 · 弓手 $archer · 重锤 $brute"
        }.getOrElse { "数据异常" }
    }

    fun typeName(t: Int) = TYPE_NAMES.getOrElse(t) { "?" }
}