import java.util.Properties


plugins {
    alias(libs.plugins.android.application)
    alias(libs.plugins.kotlin.android)
}

/* --------------------------------------------------------------------------
 * AI 关卡编剧（大模型）配置
 *
 * 优先级：环境变量 > 工程根目录的 kuro.ai.properties > 内置空值
 * kuro.ai.properties 已被 .gitignore 排除，密钥不会进版本库。
 * CI 上可通过 secrets 注入 KURO_AI_KEY / KURO_AI_BASE / KURO_AI_MODEL。
 * ------------------------------------------------------------------------ */
val aiProps = Properties().apply {
    val f = rootProject.file("kuro.ai.properties")
    if (f.exists()) f.inputStream().use { load(it) }
}
fun aiConf(key: String, def: String): String =
    System.getenv(key) ?: aiProps.getProperty(key) ?: def

val aiBase = aiConf("KURO_AI_BASE", "https://discovery-api.intern-ai.org.cn/v1")
val aiModel = aiConf("KURO_AI_MODEL", "deepseek-v4.1-flash-1017")
val aiKey = aiConf("KURO_AI_KEY", "")

android {
    namespace = "dev.kuro.gen3"
    compileSdk = 35
    ndkVersion = "27.0.12077973"

    defaultConfig {
        applicationId = "dev.kuro.gen3"
        minSdk = 26
        targetSdk = 35
        versionCode = 1
        versionName = "1.0.0"

        buildConfigField("String", "AI_BASE", "\"$aiBase\"")
        buildConfigField("String", "AI_MODEL", "\"$aiModel\"")
        buildConfigField("String", "AI_KEY", "\"$aiKey\"")

        ndk {
            abiFilters += listOf("arm64-v8a", "armeabi-v7a", "x86_64")
        }

        externalNativeBuild {
            cmake {
                arguments += listOf(
                    "-DCMAKE_BUILD_TYPE=Release",
                    "-DANDROID_ARM_NEON=ON"
                )
                cFlags += listOf("-std=c11", "-O2", "-ffast-math", "-fno-exceptions")
            }
        }
    }

    signingConfigs {
        getByName("debug") {
            // CI 环境使用仓库自带 debug keystore，保证 release APK 可直接安装
            val keystore = file("kuro-debug.keystore")
            if (keystore.exists()) {
                storeFile = keystore
                storePassword = "kurogen3"
                keyAlias = "kurogen3"
                keyPassword = "kurogen3"
            }
        }
    }

    buildTypes {
        debug {
            isMinifyEnabled = false
            isJniDebuggable = true
        }
        release {
            isMinifyEnabled = false
            isShrinkResources = false
            proguardFiles(getDefaultProguardFile("proguard-android-optimize.txt"), "proguard-rules.pro")
            signingConfig = signingConfigs.getByName("debug")
        }
    }

    externalNativeBuild {
        cmake {
            path = file("src/main/cpp/CMakeLists.txt")
            version = "3.22.1"
        }
    }

    buildFeatures {
        buildConfig = true
        viewBinding = true
    }

    compileOptions {
        sourceCompatibility = JavaVersion.VERSION_17
        targetCompatibility = JavaVersion.VERSION_17
    }

    kotlinOptions {
        jvmTarget = "17"
    }

    packaging {
        jniLibs {
            useLegacyPackaging = false
        }
        resources {
            excludes += listOf("/META-INF/{AL2.0,LGPL2.1}")
        }
    }

    androidResources {
        noCompress += listOf("qoi", "pak")
    }

    lint {
        abortOnError = false
        checkReleaseBuilds = false
    }
}

dependencies {
    implementation(libs.androidx.core.ktx)
    implementation(libs.androidx.appcompat)
    implementation(libs.androidx.activity)
    implementation(libs.androidx.constraintlayout)
    implementation(libs.material)
}