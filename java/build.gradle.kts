// SPDX-FileCopyrightText: 2026 Hytoko_cpp
// SPDX-License-Identifier: PolyForm-Strict-1.0.0
//
// Сборка Java-части WmLoader: ядро (wmloader.jar) и агент (wmloader-agent.jar).
// ASM берётся локально из ../third_party/asm (офлайн); если каталога нет — из Maven Central.
// Сборка должна работать без сети при наличии third_party/asm.

import groovy.json.JsonSlurper

plugins {
    java
}

group = "org.wmloader"
version = "1.0.0"

val asmVersion = "9.11.1"
val asmDir = layout.projectDirectory.dir("../third_party/asm").asFile
val hasLocalAsm = asmDir.isDirectory && (asmDir.listFiles()?.any { it.name.endsWith(".jar") } == true)

java {
    toolchain {
        languageVersion = JavaLanguageVersion.of(25)
    }
}

repositories {
    if (!hasLocalAsm) {
        mavenCentral()
    }
}

dependencies {
    if (hasLocalAsm) {
        implementation(fileTree(asmDir) { include("*.jar") })
    } else {
        implementation("org.ow2.asm:asm:$asmVersion")
        implementation("org.ow2.asm:asm-tree:$asmVersion")
        implementation("org.ow2.asm:asm-commons:$asmVersion")
        implementation("org.ow2.asm:asm-util:$asmVersion")
        implementation("org.ow2.asm:asm-analysis:$asmVersion")
    }
}

// Инструмент шейдера (перенос ASM в net.wmloader.shaded.asm) — отдельный сорсет.
val buildTools: SourceSet by sourceSets.creating {
    java.srcDir("build-tools")
}

dependencies {
    // шейдеру нужен ASM на этапе сборки: тот же локальный комплект, что и у ядра
    if (hasLocalAsm) {
        add("buildToolsImplementation", fileTree(asmDir) { include("*.jar") })
    } else {
        add("buildToolsImplementation", "org.ow2.asm:asm:$asmVersion")
        add("buildToolsImplementation", "org.ow2.asm:asm-tree:$asmVersion")
        add("buildToolsImplementation", "org.ow2.asm:asm-commons:$asmVersion")
    }
}

tasks.withType<JavaCompile>().configureEach {
    options.encoding = "UTF-8"
    options.release = 25
    options.compilerArgs.addAll(listOf("-Xlint:all,-restricted"))
}

val jar by tasks.existing(Jar::class) {
    archiveFileName = "wmloader.jar"
    manifest {
        attributes(
            "Implementation-Title" to "WmLoader",
            "Implementation-Version" to project.version,
        )
    }
}

val shade = tasks.register<JavaExec>("shade") {
    description = "Переносит ASM и классы ядра в net.wmloader.shaded.asm"
    dependsOn(buildTools.classesTaskName, tasks.named("classes"))
    classpath = buildTools.runtimeClasspath
    mainClass = "Shade"
    val outDir = layout.buildDirectory.dir("agent")
    outputs.dir(outDir)
    doFirst { outDir.get().asFile.deleteRecursively() }
    doFirst {
        val jars = asmDir.listFiles()?.filter { it.name.endsWith(".jar") }?.map { it.absolutePath } ?: emptyList()
        args = listOf(
            outDir.get().asFile.absolutePath,
            layout.buildDirectory.dir("classes/java/main").get().asFile.absolutePath,
        ) + jars
    }
}

val agentJar = tasks.register<Jar>("agentJar") {
    description = "Самодостаточный агент: ядро + релоцированный ASM"
    dependsOn(shade)
    archiveFileName = "wmloader-agent.jar"
    from(layout.buildDirectory.dir("agent"))
    manifest {
        attributes(
            "Premain-Class" to "net.wmloader.bootstrap.WmPremain",
            "Agent-Class" to "net.wmloader.bootstrap.WmPremain",
            "Can-Retransform-Classes" to "true",
            "Main-Class" to "net.wmloader.bootstrap.WmBootstrap",
            "Implementation-Title" to "WmLoader",
            "Implementation-Version" to project.version,
        )
    }
}

// ── тесты ────────────────────────────────────────────────────────────────
// Обычный `test` не трогает игру: тесты — обычные main(), запускаются через JavaExec.
// `testGame` — то, что требует jar игры, компилятора WrkMine или libwmloader.dylib.

val referenceJar = providers.systemProperty("wm.jar")
    .orElse(providers.environmentVariable("WM_REFERENCE_JAR"))

tasks.register<JavaExec>("testFast") {
    group = "verification"
    description = "Быстрые тесты без jar игры"
    dependsOn(tasks.named("testClasses"))
    classpath = sourceSets.test.get().runtimeClasspath
    mainClass = "net.wmloader.test.FastTests"
    val nativeLib = System.getProperty("wmloader.native") ?: "../build-native/libwmloader.dylib"
    systemProperty("wmloader.native", nativeLib)
    if (referenceJar.isPresent) {
        systemProperty("wm.jar", referenceJar.get())
    }
    jvmArgs("--enable-native-access=ALL-UNNAMED")
    doFirst {
        logger.lifecycle("тесты: jar=${referenceJar.orNull ?: "(по умолчанию из TestSupport)"}, ядро=$nativeLib")
    }

}

tasks.register<JavaExec>("testGame") {
    group = "verification"
    description = "Тесты с настоящим jar игры / ядром / компилятором (нужен эталонный client.jar)"
    dependsOn(tasks.named("testClasses"))
    classpath = sourceSets.test.get().runtimeClasspath
    mainClass = "net.wmloader.test.GameTests"
    val nativeLib = System.getProperty("wmloader.native") ?: "../build-native/libwmloader.dylib"
    systemProperty("wmloader.native", nativeLib)
    if (referenceJar.isPresent) {
        systemProperty("wm.jar", referenceJar.get())
    }
    jvmArgs("--enable-native-access=ALL-UNNAMED")
    doFirst {
        logger.lifecycle("тесты: jar=${referenceJar.orNull ?: "(по умолчанию из TestSupport)"}, ядро=$nativeLib")
    }

}

// `test` остаётся валидной точкой входа Gradle, но реально запускает быстрый набор.
tasks.named("test") { enabled = false }
tasks.named("check") { dependsOn("testFast") }

// ── запуск игры ──────────────────────────────────────────────────────────
// Класспуть и JVM-аргументы берутся из version json установленного Minecraft.
// Параметры: -PgameDir=… -Pversion=26.3-mcp|-Pversion=26.3 -Pmods=… -PrunDir=…

fun jsonMap(file: File): Map<String, Any?> = JsonSlurper().parse(file) as Map<String, Any?>

/** Каталог установки Minecraft: macOS/Windows/Linux + переопределение -PminecraftHome. */
fun minecraftHome(): File {
    providers.gradleProperty("minecraftHome").orNull?.let { return file(it) }
    val os = System.getProperty("os.name").lowercase()
    val home = File(System.getProperty("user.home"))
    return when {
        os.contains("mac") -> File(home, "Library/Application Support/minecraft")
        os.contains("win") -> File(System.getenv("APPDATA") ?: home.absolutePath, ".minecraft")
        else -> File(home, ".minecraft")
    }
}

data class Launch(val mainClass: String, val classpath: List<File>, val jvmArgs: List<String>)

/** Собирает mainClass, classpath и ванильные JVM-аргументы по version json. */
fun launchFor(version: String): Launch {
    val mcHome = minecraftHome()
    val versionDir = File(mcHome, "versions/$version")
    val versionJson = File(versionDir, "$version.json")
    val clientJar = versionDir.listFiles { f -> f.name.endsWith(".jar") }?.firstOrNull()
        ?: throw GradleException("нет jar версии $version в $versionDir — укажите -Pversion или -PminecraftHome")
    if (!versionJson.isFile) {
        throw GradleException("нет $versionJson — версия $version не установлена")
    }
    val root = jsonMap(versionJson)
    val librariesDir = File(mcHome, "libraries")
    val artifacts = mutableListOf<File>()
    @Suppress("UNCHECKED_CAST")
    for (library in (root["libraries"] as List<Map<String, Any?>>)) {
        val downloads = library["downloads"] as? Map<*, *> ?: continue
        val artifact = downloads["artifact"] as? Map<*, *> ?: continue
        val path = artifact["path"] as? String ?: continue
        val jar = File(librariesDir, path)
        if (jar.isFile) {
            artifacts += jar
        }
    }
    val jvmArgs = mutableListOf<String>()

    @Suppress("UNCHECKED_CAST")
    fun collect(node: Any?) {
        when (node) {
            is String -> jvmArgs += node
            is List<*> -> node.forEach { collect(it) }
            is Map<*, *> -> {
                val rules = node["rules"] as? List<Map<String, Any?>>
                val allowed = rules == null || rules.any { rule ->
                    val os = rule["os"] as? Map<*, *>
                    val name = os?.get("name") as? String
                    name == null || name == System.getProperty("os.name").lowercase().substringBefore(" ")
                }
                if (allowed) {
                    collect(node["value"])
                }
            }
        }
    }
    collect(root["arguments"])
    return Launch(
        mainClass = root["mainClass"] as? String ?: "net.minecraft.client.main.Main",
        classpath = listOf(clientJar) + artifacts,
        jvmArgs = jvmArgs,
    )
}

fun runDir(): File = file(providers.gradleProperty("runDir").orNull ?: "run")

fun prepareRuntime(): Triple<Launch, File, File> {
    val version = providers.gradleProperty("version").orNull ?: "26.3-mcp"
    val launch = launchFor(version)
    val run = runDir()
    val mods = file(providers.gradleProperty("mods").orNull ?: File(run, "mods").path)
    File(run, "profiles").mkdirs()
    File(run, "logs").mkdirs()
    mods.mkdirs()
    // профиль версии всегда кладём рядом, чтобы агент нашёл его без правок конфига
    val profileSource = file("profiles/minecraft-26.3.json")
    if (profileSource.isFile) {
        profileSource.copyTo(File(run, "profiles/minecraft-26.3.json"), overwrite = true)
    }
    val config = File(run, "wmloader.json")
    if (!config.isFile) {
        config.writeText(
            """
            {
              "profile": "minecraft-26.3",
              "profilesDir": "profiles",
              "modsDir": "mods",
              "nativeLib": "../build-native/libwmloader.dylib",
              "mode": "agent",
              "side": "client",
              "strict": false,
              "verify": false,
              "contentProviders": [],
              "events": [],
              "publishSnapshot": false
            }
            """.trimIndent() + "\n"
        )
    }
    return Triple(launch, run, mods)
}

tasks.register<JavaExec>("runClient") {
    group = "application"
    description = "Настоящий клиент 26.3 с агентом (нужно разрешение владельца машины: открывается окно)"
    dependsOn(agentJar)
    val launch = providers.provider { prepareRuntime() }
    mainClass = "net.minecraft.client.main.Main"
    doFirst {
        val (prepared, run, _) = launch.get()
        classpath = files(prepared.classpath)
        workingDir = run
        jvmArgs(
            "-XstartOnFirstThread",
            "--enable-native-access=ALL-UNNAMED",
            "-javaagent:${tasks.named<Jar>("agentJar").get().archiveFile.get().asFile.absolutePath}",
            "-Dwmloader.home=${run.absolutePath}",
        )
        args(
            "--username", providers.gradleProperty("username").orNull ?: "DevAgent",
            "--version", providers.gradleProperty("version").orNull ?: "26.3-mcp",
            "--gameDir", run.absolutePath,
            "--assetsDir", File(minecraftHome(), "assets").absolutePath,
            "--assetIndex", providers.gradleProperty("assetIndex").orNull ?: "34",
            "--accessToken", "0",
            "--uuid", "00000000000000000000000000000001",
            "--versionType", "release",
        )
    }
}

tasks.register<JavaExec>("runServer") {
    group = "application"
    description = "Dedicated-сервер без окна с агентом (логи в run/logs)"
    dependsOn(agentJar)
    val launch = providers.provider { prepareRuntime() }
    mainClass = "net.minecraft.server.Main"
    doFirst {
        val (prepared, run, mods) = launch.get()
        classpath = files(prepared.classpath)
        workingDir = run
        File(run, "eula.txt").writeText("eula=true\n")
        // снимаем залипший лок мира от предыдущего прогона: иначе сервер не стартует
        File(run, "world/session.lock").delete()
        val props = File(run, "server.properties")
        if (!props.isFile) {
            props.writeText("level-type=minecraft\\:flat\nonline-mode=false\nmax-tick-time=-1\n")
        }
        jvmArgs(
            "--enable-native-access=ALL-UNNAMED",
            "-javaagent:${tasks.named<Jar>("agentJar").get().archiveFile.get().asFile.absolutePath}",
            "-Dwmloader.home=${run.absolutePath}",
        )
        args("--nogui", "--universe", run.absolutePath)
        logger.lifecycle("WmLoader: сервер стартует, моды из $mods, логи в ${File(run, "logs")}")
    }
}
