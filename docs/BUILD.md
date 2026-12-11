# 构建说明

## 版本矩阵

| 组件 | 版本 | 说明 |
| --- | --- | --- |
| JDK | 17 | AGP 8.7 要求 17+ |
| Gradle | 8.9 | 仓库内已带 wrapper |
| AGP | 8.7.3 | `gradle/libs.versions.toml` |
| Kotlin | 2.0.21 | 只用于壳层 |
| NDK | 27.0.12077973 | `ndkVersion` 已固定 |
| CMake | 3.22.1 | AGP 内置要求 |
| compileSdk / targetSdk | 35 / 35 | |
| minSdk | 26 | AAudio 需要 26+ |

## 本地

```bash
export ANDROID_HOME=$HOME/Android/Sdk
export ANDROID_NDK_HOME=$ANDROID_HOME/ndk/27.0.12077973
export JAVA_HOME=/path/to/jdk-17

# 1) 资源（如已提交可跳过）
python3 tools/pack_assets.py

# 2) 构建
./gradlew :app:assembleDebug
./gradlew :app:assembleRelease

# 3) 安装 / 看日志
./gradlew :app:installDebug
adb logcat -s KURO
```

`adb logcat -s KURO` 能看到引擎启动日志：GPU 型号、GL 版本、字体载入、波次载入。

## 只编 native 部分

```bash
cmake -S app/src/main/cpp -B /tmp/kuro-build \
  -DCMAKE_TOOLCHAIN_FILE=$ANDROID_NDK_HOME/build/cmake/android.toolchain.cmake \
  -DANDROID_ABI=arm64-v8a -DANDROID_PLATFORM=android-26
cmake --build /tmp/kuro-build -j
```

## 签名

仓库里带了 `app/kuro-debug.keystore`（口令 `kurogen3`，别名 `kurogen3`），
仅用于让 CI 产出的 release APK **可以直接安装**。上架请换自己的 keystore，
并把口令放进 GitHub Secrets，不要提交。

## CI

`.github/workflows/android-ci.yml`：

1. `actions/checkout`
2. 跑 `tools/pack_assets.py` 重新生成资源（防止图集与代码脱节）
3. `setup-java` (temurin 17) + `android-actions/setup-android`
4. `sdkmanager` 安装 platform-35 / build-tools 35 / NDK 27 / CMake 3.22
5. `gradle/actions/setup-gradle` 缓存
6. `assembleDebug` + `assembleRelease`
7. 收集 APK → `actions/upload-artifact`（`kuro-gen3-apk`）
8. tag 推送时自动创建 GitHub Release 并附 APK

## 常见问题

| 现象 | 处理 |
| --- | --- |
| `NDK not configured` | 确认 `ANDROID_NDK_HOME` 指向 `ndk/27.0.12077973`，或让 Android Studio 自动安装 |
| `k_common.h not found` | CMake 的 include 目录必须包含 `engine/*` 各子目录，见 CMakeLists |
| 真机黑屏但日志正常 | 设备不支持 GLES3；`MainActivity` 的 GPU 探测会显示 `GLES 探测失败` |
| 无声音 | 部分机型 AAudio 低延迟模式被占用；日志会打印 `AAudio 打开失败`，引擎自动静音运行 |
| 装 release 报签名冲突 | 先卸载旧包（debug 与 release 签名不同） |